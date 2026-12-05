import json
import os
import sqlite3
import sys
from pathlib import Path

PORT_DEFAULT = 45872
SHARED_SECRET_DEFAULT = "123456789123456789"


def get_data_dir():
    root = Path(sys.executable).resolve().parent if getattr(sys, "frozen", False) else Path(__file__).resolve().parent.parent
    path = root / "data"
    path.mkdir(parents=True, exist_ok=True)
    return path


DATA_DIR = get_data_dir()
CONFIG_FILE = DATA_DIR / "settings.json"
DB_FILE = DATA_DIR / "history.sqlite3"


def load_config():
    cfg = {"port": PORT_DEFAULT, "receive_dir": str(Path.home() / "HamFile-Received"),
           "shared_secret": SHARED_SECRET_DEFAULT, "allowed_senders": "10.102.62.0/24,10.102.162.0/24",
           "max_file_mb": 1024, "contacts": []}
    try:
        if CONFIG_FILE.exists():
            saved = json.loads(CONFIG_FILE.read_text(encoding="utf-8"))
            if isinstance(saved, dict):
                cfg.update(saved)
    except (OSError, ValueError):
        pass
    if not isinstance(cfg.get("contacts"), list):
        cfg["contacts"] = []
    if not str(cfg.get("allowed_senders", "")).strip():
        cfg["allowed_senders"] = "10.102.62.0/24,10.102.162.0/24"
    # All HamFile installations use the same built-in network secret.
    cfg["shared_secret"] = SHARED_SECRET_DEFAULT
    save_config(cfg)
    return cfg


def save_config(cfg):
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    tmp = CONFIG_FILE.with_suffix(".tmp")
    tmp.write_text(json.dumps(cfg, ensure_ascii=False, indent=2), encoding="utf-8")
    os.replace(str(tmp), str(CONFIG_FILE))


def init_db():
    with sqlite3.connect(str(DB_FILE)) as con:
        con.execute("""CREATE TABLE IF NOT EXISTS transfers (
            id INTEGER PRIMARY KEY AUTOINCREMENT, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
            direction TEXT NOT NULL, peer TEXT NOT NULL, filename TEXT NOT NULL,
            size INTEGER NOT NULL, status TEXT NOT NULL, detail TEXT NOT NULL DEFAULT '')""")


def add_history(direction, peer, filename, size, status, detail=""):
    init_db()
    with sqlite3.connect(str(DB_FILE)) as con:
        con.execute("INSERT INTO transfers(direction,peer,filename,size,status,detail) VALUES(?,?,?,?,?,?)",
                    (direction, peer, filename, int(size), status, detail))


def get_history(limit=250):
    init_db()
    with sqlite3.connect(str(DB_FILE)) as con:
        con.row_factory = sqlite3.Row
        return [dict(row) for row in con.execute(
            "SELECT created_at,direction,peer,filename,size,status,detail FROM transfers ORDER BY id DESC LIMIT ?",
            (int(limit),)).fetchall()]
