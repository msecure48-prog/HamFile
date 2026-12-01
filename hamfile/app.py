import queue
import secrets
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from pathlib import Path

from .config import load_config, save_config, get_history, init_db
from .receiver import Receiver
from .sender import send_many


class HamFileApp:
    def __init__(self, root):
        self.root = root
        self.root.title("هم‌فایل | HamFile")
        self.root.geometry("900x650")
        self.root.minsize(760, 560)
        self.config = load_config()
        if not self.config.get("shared_secret"):
            self.config["shared_secret"] = secrets.token_urlsafe(32)
            save_config(self.config)
        init_db()
        self.events = queue.Queue()
        self.files = []
        self.receiver = None
        self._style()
        self._build()
        self.root.after(250, self._poll)
        self.refresh_history()
        self.root.protocol("WM_DELETE_WINDOW", self.close)

    def _style(self):
        self.root.configure(bg="#f3f6fb")
        style = ttk.Style()
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        style.configure("TNotebook", background="#f3f6fb")
        style.configure("TNotebook.Tab", padding=(18, 9), font=("Tahoma", 10))
        style.configure("TButton", padding=7, font=("Tahoma", 9))
        style.configure("Treeview", rowheight=27, font=("Tahoma", 9))
        style.configure("Treeview.Heading", font=("Tahoma", 9, "bold"))

    def _build(self):
        header = tk.Frame(self.root, bg="#17365d", height=70)
        header.pack(fill="x")
        tk.Label(header, text="هم‌فایل", fg="white", bg="#17365d",
                 font=("Tahoma", 19, "bold")).pack(side="right", padx=22, pady=15)
        tk.Label(header, text="تبادل مستقیم فایل در شبکه داخلی", fg="#dce8f7",
                 bg="#17365d", font=("Tahoma", 10)).pack(side="right", pady=22)
        self.tabs = ttk.Notebook(self.root)
        self.tabs.pack(fill="both", expand=True, padx=14, pady=14)
        self.send_tab = tk.Frame(self.tabs, bg="#f3f6fb")
        self.receive_tab = tk.Frame(self.tabs, bg="#f3f6fb")
        self.history_tab = tk.Frame(self.tabs, bg="#f3f6fb")
        self.settings_tab = tk.Frame(self.tabs, bg="#f3f6fb")
        self.tabs.add(self.send_tab, text="ارسال فایل")
        self.tabs.add(self.receive_tab, text="دریافت فایل")
        self.tabs.add(self.history_tab, text="تاریخچه")
        self.tabs.add(self.settings_tab, text="تنظیمات")
        self._build_send()
        self._build_receive()
        self._build_history()
        self._build_settings()

    def _section(self, parent, title):
        tk.Label(parent, text=title, bg="#f3f6fb", fg="#17365d",
                 font=("Tahoma", 12, "bold")).pack(anchor="e", padx=18, pady=(18, 8))

    def _build_send(self):
        self._section(self.send_tab, "انتخاب فایل‌ها و مقصدها")
        row = tk.Frame(self.send_tab, bg="#f3f6fb")
        row.pack(fill="x", padx=18)
        tk.Button(row, text="انتخاب فایل‌ها", command=self.pick_files).pack(side="right")
        self.file_label = tk.Label(row, text="هنوز فایلی انتخاب نشده", bg="#f3f6fb", anchor="e")
        self.file_label.pack(side="right", padx=12)
        tk.Label(self.send_tab, text="IP مقصدها (با کاما یا خط جدید جدا کنید):",
                 bg="#f3f6fb", font=("Tahoma", 9)).pack(anchor="e", padx=20, pady=(22, 5))
        self.hosts = tk.Text(self.send_tab, height=4, font=("Consolas", 11), wrap="word")
        self.hosts.pack(fill="x", padx=20)
        self.send_button = tk.Button(self.send_tab, text="شروع ارسال", bg="#1769aa", fg="white",
                                     font=("Tahoma", 10, "bold"), command=self.start_send)
        self.send_button.pack(anchor="e", padx=20, pady=15)
        self.send_log = tk.Text(self.send_tab, height=12, state="disabled", font=("Tahoma", 9))
        self.send_log.pack(fill="both", expand=True, padx=20, pady=(0, 15))

    def pick_files(self):
        chosen = filedialog.askopenfilenames(title="انتخاب فایل")
        if chosen:
            self.files = list(chosen)
            self.file_label.config(text="{} فایل انتخاب شد".format(len(self.files)))

    def log_send(self, text):
        self.send_log.configure(state="normal")
        self.send_log.insert("end", text + "\n")
        self.send_log.see("end")
        self.send_log.configure(state="disabled")

    def start_send(self):
        hosts = [x.strip() for x in self.hosts.get("1.0", "end").replace("\n", ",").split(",") if x.strip()]
        if not hosts or not self.files:
            messagebox.showwarning("اطلاعات ناقص", "فایل و حداقل یک IP مقصد انتخاب کنید.")
            return
        if not self.config.get("shared_secret"):
            messagebox.showerror("تنظیمات", "ابتدا رمز مشترک را تنظیم کنید.")
            return
        self.send_button.config(state="disabled")
        self.log_send("ارسال شروع شد...")
        def worker():
            results = send_many(hosts, self.config["port"], self.files, self.config["shared_secret"])
            self.events.put(("send_done", results))
        threading.Thread(target=worker, daemon=True).start()

    def _build_receive(self):
        self._section(self.receive_tab, "وضعیت دریافت")
        self.receive_status = tk.Label(self.receive_tab, text="دریافت غیرفعال است",
                                       bg="#f3f6fb", font=("Tahoma", 12))
        self.receive_status.pack(pady=25)
        tk.Button(self.receive_tab, text="فعال‌سازی دریافت", command=self.start_receiver).pack(pady=8)
        tk.Button(self.receive_tab, text="توقف دریافت", command=self.stop_receiver).pack(pady=8)
        tk.Label(self.receive_tab, text="برای دریافت فایل، این برنامه باید روی رایانه مقصد باز و دریافت فعال باشد.",
                 bg="#f3f6fb", font=("Tahoma", 9)).pack(pady=20)

    def start_receiver(self):
        try:
            self.receiver = Receiver(self.config, lambda msg: self.events.put(("event", msg)))
            self.receiver.start()
            self.receive_status.config(text="دریافت فعال است")
        except Exception as exc:
            messagebox.showerror("خطای دریافت", str(exc))

    def stop_receiver(self):
        if self.receiver:
            self.receiver.stop()
            self.receiver = None
        self.receive_status.config(text="دریافت غیرفعال است")

    def _build_history(self):
        self._section(self.history_tab, "آخرین انتقال‌ها")
        cols = ("created_at", "direction", "peer", "filename", "size", "status")
        self.history = ttk.Treeview(self.history_tab, columns=cols, show="headings")
        headings = {"created_at":"زمان", "direction":"نوع", "peer":"IP طرف مقابل",
                    "filename":"نام فایل", "size":"حجم (بایت)", "status":"وضعیت"}
        for col in cols:
            self.history.heading(col, text=headings[col])
            self.history.column(col, width=120, anchor="center")
        self.history.pack(fill="both", expand=True, padx=15, pady=10)
        tk.Button(self.history_tab, text="به‌روزرسانی", command=self.refresh_history).pack(anchor="e", padx=15, pady=8)

    def refresh_history(self):
        if not hasattr(self, "history"):
            return
        for item in self.history.get_children():
            self.history.delete(item)
        for row in get_history():
            self.history.insert("", "end", values=tuple(row[k] for k in
                ("created_at", "direction", "peer", "filename", "size", "status")))

    def _build_settings(self):
        self._section(self.settings_tab, "تنظیمات ارتباط و امنیت")
        self.port_var = tk.StringVar(value=str(self.config["port"]))
        self.secret_var = tk.StringVar(value=self.config["shared_secret"])
        self.folder_var = tk.StringVar(value=self.config["receive_dir"])
        self.allowed_var = tk.StringVar(value=self.config.get("allowed_senders", ""))
        self._setting_entry(self.settings_tab, "پورت TCP", self.port_var)
        self._setting_entry(self.settings_tab, "رمز مشترک (در همه رایانه‌ها یکسان)", self.secret_var)
        self._setting_entry(self.settings_tab, "پوشه دریافت", self.folder_var)
        self._setting_entry(self.settings_tab, "IPهای مجاز فرستنده (خالی = همه؛ یا IP/CIDR با کاما)", self.allowed_var)
        tk.Button(self.settings_tab, text="انتخاب پوشه", command=self.choose_folder).pack(anchor="e", padx=22, pady=5)
        tk.Button(self.settings_tab, text="ذخیره تنظیمات", command=self.save_settings).pack(anchor="e", padx=22, pady=12)
        tk.Label(self.settings_tab, text="هشدار: این نسخه رمزنگاری TLS ندارد. فقط در شبکه داخلی مورد اعتماد استفاده شود.",
                 bg="#f3f6fb", fg="#9b2c2c", font=("Tahoma", 9, "bold")).pack(anchor="e", padx=20, pady=10)

    def _setting_entry(self, parent, label, var):
        tk.Label(parent, text=label, bg="#f3f6fb", font=("Tahoma", 9)).pack(anchor="e", padx=22, pady=(10, 3))
        tk.Entry(parent, textvariable=var, justify="right", width=75).pack(anchor="e", padx=22)

    def choose_folder(self):
        folder = filedialog.askdirectory()
        if folder:
            self.folder_var.set(folder)

    def save_settings(self):
        try:
            port = int(self.port_var.get())
            if not 1024 <= port <= 65535:
                raise ValueError("پورت باید بین 1024 تا 65535 باشد.")
            if len(self.secret_var.get()) < 16:
                raise ValueError("رمز مشترک باید حداقل 16 نویسه داشته باشد.")
            self.config.update({"port": port, "shared_secret": self.secret_var.get(),
                                "receive_dir": self.folder_var.get(),
                                "allowed_senders": self.allowed_var.get()})
            save_config(self.config)
            messagebox.showinfo("تنظیمات", "تنظیمات ذخیره شد. اگر دریافت فعال است، آن را متوقف و دوباره فعال کنید.")
        except ValueError as exc:
            messagebox.showerror("تنظیمات نامعتبر", str(exc))

    def _poll(self):
        try:
            while True:
                kind, payload = self.events.get_nowait()
                if kind == "event":
                    self.receive_status.config(text=payload)
                elif kind == "send_done":
                    self.send_button.config(state="normal")
                    for host, ok, result in payload:
                        self.log_send("{} : {}".format(host, "موفق" if ok else "ناموفق"))
                        if not ok:
                            self.log_send("  " + str(result))
                    self.refresh_history()
        except queue.Empty:
            pass
        self.root.after(250, self._poll)

    def close(self):
        self.stop_receiver()
        self.root.destroy()


def main():
    root = tk.Tk()
    HamFileApp(root)
    root.mainloop()
