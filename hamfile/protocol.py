import hashlib
import hmac
import json
import os
import re
import struct

CHUNK = 65536
MAX_HEADER = 1024 * 1024


class TransferError(Exception):
    pass


def recv_exact(sock, count):
    parts = []
    left = count
    while left:
        data = sock.recv(min(CHUNK, left))
        if not data:
            raise TransferError("ارتباط شبکه هنگام انتقال قطع شد.")
        parts.append(data)
        left -= len(data)
    return b"".join(parts)


def send_json(sock, obj):
    raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
    if len(raw) > MAX_HEADER:
        raise TransferError("اطلاعات ارسالی بیش از حد بزرگ است.")
    sock.sendall(struct.pack("!I", len(raw)) + raw)


def recv_json(sock):
    size = struct.unpack("!I", recv_exact(sock, 4))[0]
    if not 1 <= size <= MAX_HEADER:
        raise TransferError("سربرگ دریافتی نامعتبر است.")
    try:
        return json.loads(recv_exact(sock, size).decode("utf-8"))
    except (ValueError, UnicodeDecodeError):
        raise TransferError("قالب پیام دریافتی نامعتبر است.")


def proof(secret, challenge):
    return hmac.new(secret.encode("utf-8"), challenge, hashlib.sha256).hexdigest()


def safe_name(name):
    name = os.path.basename(str(name).replace("\\", "/"))
    name = re.sub(r'[<>:"/\\|?*\x00-\x1f]', "_", name).strip(" .")
    if not name or name in (".", ".."):
        raise TransferError("نام فایل معتبر نیست.")
    return name[:180]


def file_hash(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(CHUNK), b""):
            digest.update(chunk)
    return digest.hexdigest()


def send_file(sock, path, progress=None):
    total = os.path.getsize(path)
    sent = 0
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(CHUNK), b""):
            sock.sendall(chunk)
            sent += len(chunk)
            if progress:
                progress(sent, total)


def receive_file(sock, path, size):
    digest = hashlib.sha256()
    left = size
    with open(path, "wb") as f:
        while left:
            chunk = sock.recv(min(CHUNK, left))
            if not chunk:
                raise TransferError("ارتباط هنگام دریافت فایل قطع شد.")
            f.write(chunk)
            digest.update(chunk)
            left -= len(chunk)
    return digest.hexdigest()
