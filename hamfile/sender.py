import os
import socket
from concurrent.futures import ThreadPoolExecutor, as_completed

from .config import add_history
from .protocol import recv_exact, recv_json, send_json, proof, file_hash, send_file, TransferError


def send_to_host(host, port, paths, secret, progress=None):
    results = []
    total_bytes = sum(os.path.getsize(p) for p in paths)
    completed_before = 0
    with socket.create_connection((host, int(port)), timeout=20) as sock:
        sock.settimeout(240)
        challenge = recv_exact(sock, 32)
        sock.sendall(proof(secret, challenge).encode("ascii"))
        auth = recv_json(sock)
        if not auth.get("ok"):
            raise TransferError(auth.get("error", "احراز هویت ناموفق بود."))
        entries = [{"name": os.path.basename(p), "size": os.path.getsize(p), "sha256": file_hash(p)} for p in paths]
        send_json(sock, {"files": entries})

        # Wait until the receiver explicitly approves the incoming transfer.
        approval = recv_json(sock)
        if not approval.get("ok"):
            raise TransferError(approval.get("error", "گیرنده درخواست دریافت را نپذیرفت."))
        selected_indices = approval.get("selected_indices")
        if not isinstance(selected_indices, list):
            raise TransferError("فهرست فایل‌های انتخاب‌شده از گیرنده معتبر نیست.")
        selected = []
        for index in selected_indices:
            if isinstance(index, int) and 0 <= index < len(paths):
                selected.append((paths[index], entries[index]))
        if not selected:
            raise TransferError("گیرنده هیچ فایلی را برای دریافت انتخاب نکرده است.")
        selected_total = sum(entry["size"] for _, entry in selected)

        for path, entry in selected:
            def on_file_progress(sent, size):
                if progress:
                    progress(host, completed_before + sent, selected_total)
            send_file(sock, path, on_file_progress)
            ack = recv_json(sock)
            if not ack.get("ok"):
                raise TransferError(ack.get("error", "تأیید دریافت فایل ناموفق بود."))
            results.append((entry["name"], entry["size"]))
            completed_before += entry["size"]
            if progress:
                progress(host, completed_before, selected_total)
        final = recv_json(sock)
        if not final.get("ok"):
            raise TransferError(final.get("error", "انتقال کامل نشد."))
    for name, size in results:
        add_history("ارسال", host, name, size, "موفق")
    return results


def send_many(hosts, port, paths, secret, progress=None):
    output = []
    with ThreadPoolExecutor(max_workers=min(12, max(1, len(hosts)))) as pool:
        jobs = {pool.submit(send_to_host, host, port, paths, secret,
                            (lambda h, done, total: progress(h, done, total)) if progress else None): host
                for host in hosts}
        for job in as_completed(jobs):
            host = jobs[job]
            try:
                output.append((host, True, job.result()))
            except Exception as exc:
                detail = str(exc) or exc.__class__.__name__
                output.append((host, False, detail))
                for path in paths:
                    try:
                        add_history("ارسال", host, os.path.basename(path), os.path.getsize(path), "ناموفق", detail)
                    except OSError:
                        pass
    return output


def check_connection(host, port, secret):
    """Authenticate and verify that the remote HamFile receiver is ready."""
    with socket.create_connection((host, int(port)), timeout=5) as sock:
        sock.settimeout(8)
        challenge = recv_exact(sock, 32)
        sock.sendall(proof(secret, challenge).encode("ascii"))
        auth = recv_json(sock)
        if not auth.get("ok"):
            raise TransferError(auth.get("error", "احراز هویت ناموفق بود."))
        send_json(sock, {"action": "ping"})
        response = recv_json(sock)
        if not response.get("ok"):
            raise TransferError(response.get("error", "مقصد پاسخ معتبر نداد."))
    return True
