import ipaddress
import os
import secrets
import socket
import threading
from pathlib import Path

from .config import add_history
from .protocol import TransferError, proof, recv_exact, recv_json, send_json, receive_file, safe_name


class Receiver:
    def __init__(self, config, notify=None):
        self.config = config
        self.notify = notify or (lambda msg: None)
        self.server = None
        self.thread = None
        self.stop_event = threading.Event()

    def start(self):
        if self.thread and self.thread.is_alive():
            return
        self.stop_event.clear()
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind(("0.0.0.0", int(self.config["port"])))
        server.listen(32)
        server.settimeout(1)
        self.server = server
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()
        self.notify("دریافت فعال شد؛ پورت {}".format(self.config["port"]))

    def stop(self):
        self.stop_event.set()
        if self.server:
            try:
                self.server.close()
            except OSError:
                pass
        self.server = None

    def _loop(self):
        while not self.stop_event.is_set():
            try:
                conn, addr = self.server.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            threading.Thread(target=self._handle, args=(conn, addr[0]), daemon=True).start()

    def _ip_allowed(self, peer):
        raw = str(self.config.get("allowed_senders", "")).strip()
        if not raw:
            return True
        try:
            ip = ipaddress.ip_address(peer)
            return any(ip in ipaddress.ip_network(item.strip(), strict=False)
                       for item in raw.replace("\\n", ",").split(",") if item.strip())
        except ValueError:
            return False

    def _handle(self, conn, peer):
        current = "—"
        size = 0
        try:
            conn.settimeout(180)
            if not self._ip_allowed(peer):
                raise TransferError("IP فرستنده در فهرست مجاز نیست.")
            challenge = secrets.token_bytes(32)
            conn.sendall(challenge)
            received = recv_exact(conn, 64).decode("ascii", "ignore")
            expected = proof(str(self.config["shared_secret"]), challenge)
            if not secrets.compare_digest(received, expected):
                raise TransferError("رمز مشترک نادرست است.")
            send_json(conn, {"ok": True})
            manifest = recv_json(conn)
            if isinstance(manifest, dict) and manifest.get("action") == "ping":
                send_json(conn, {"ok": True, "message": "connected"})
                return
            files = manifest.get("files", []) if isinstance(manifest, dict) else []
            if not isinstance(files, list) or not files or len(files) > 100:
                raise TransferError("فهرست فایل‌ها معتبر نیست.")
            limit = int(self.config.get("max_file_mb", 1024)) * 1024 * 1024
            normalized = []
            total = 0
            for item in files:
                if not isinstance(item, dict):
                    raise TransferError("مشخصات فایل نامعتبر است.")
                name = safe_name(item.get("name", ""))
                file_size = int(item.get("size", -1))
                expected_hash = str(item.get("sha256", ""))
                if file_size < 0 or len(expected_hash) != 64:
                    raise TransferError("مشخصات فایل نامعتبر است.")
                normalized.append({"name": name, "size": file_size})
                total += file_size
            if total > limit:
                raise TransferError("حجم کل فایل‌ها از سقف مجاز بیشتر است.")

            # Ask the user before accepting any file bytes.
            approval = {"event": threading.Event(), "accepted": False}
            request = {
                "type": "incoming_request",
                "peer": peer,
                "files": normalized,
                "total_size": total,
                "approval": approval,
            }
            self.notify(request)
            if not approval["event"].wait(180):
                raise TransferError("مهلت تأیید دریافت به پایان رسید.")
            if not approval["accepted"]:
                raise TransferError("گیرنده درخواست دریافت را رد کرد.")

            selected_indices = approval.get("selected_indices")
            if not isinstance(selected_indices, list):
                selected_indices = list(range(len(files)))
            selected_indices = sorted({int(index) for index in selected_indices
                                       if isinstance(index, int) and 0 <= index < len(files)})
            if not selected_indices:
                raise TransferError("هیچ فایلی برای دریافت انتخاب نشده است.")

            selected_files = [files[index] for index in selected_indices]
            selected_metadata = [normalized[index] for index in selected_indices]
            folder = Path(self.config["receive_dir"]).expanduser()
            folder.mkdir(parents=True, exist_ok=True)
            send_json(conn, {"ok": True, "approved": True,
                             "selected_indices": selected_indices})
            for item, metadata in zip(selected_files, selected_metadata):
                current = metadata["name"]
                size = metadata["size"]
                expected_hash = str(item.get("sha256", ""))
                target = folder / current
                stem, suffix, index = target.stem, target.suffix, 1
                while target.exists():
                    target = folder / "{} ({}){}".format(stem, index, suffix)
                    index += 1
                temp = target.with_name(target.name + ".part")
                actual = receive_file(conn, str(temp), size)
                if not secrets.compare_digest(actual, expected_hash):
                    temp.unlink(missing_ok=True)
                    raise TransferError("کنترل سلامت فایل ناموفق بود.")
                os.replace(str(temp), str(target))
                add_history("دریافت", peer, target.name, size, "موفق")
                send_json(conn, {"ok": True, "filename": target.name})
                self.notify("فایل دریافت شد: {}".format(target.name))
            send_json(conn, {"ok": True})
        except Exception as exc:
            detail = str(exc) or exc.__class__.__name__
            try:
                add_history("دریافت", peer, current, size, "ناموفق", detail)
            except Exception:
                pass
            try:
                send_json(conn, {"ok": False, "error": detail})
            except Exception:
                pass
            self.notify("خطای دریافت از {}: {}".format(peer, detail))
        finally:
            try:
                conn.close()
            except OSError:
                pass
