import ipaddress
import os
import queue
import secrets
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk, simpledialog

from .config import load_config, save_config, get_history, init_db
from .receiver import Receiver
from .sender import send_many, check_connection

APP_PASSWORD = "12345678"
NETWORKS = (ipaddress.ip_network("10.102.62.0/24"), ipaddress.ip_network("10.102.162.0/24"))


def allowed_target(value):
    try:
        address = ipaddress.ip_address(value.strip())
        return any(address in network for network in NETWORKS)
    except ValueError:
        return False


class LoginWindow:
    def __init__(self, root, on_success):
        self.root = root
        self.on_success = on_success
        self.window = tk.Toplevel(root)
        self.window.title("ورود به هم‌فایل")
        self.window.geometry("390x290")
        self.window.resizable(False, False)
        self.window.configure(bg="#172554")
        self.window.protocol("WM_DELETE_WINDOW", root.destroy)
        tk.Label(self.window, text="هم‌فایل", bg="#172554", fg="white",
                 font=("Tahoma", 25, "bold")).pack(pady=(28, 4))
        tk.Label(self.window, text="سامانه تبادل فایل در شبکه داخلی", bg="#172554",
                 fg="#bfdbfe", font=("Tahoma", 10)).pack(pady=(0, 20))
        tk.Label(self.window, text="رمز ورود را وارد کنید", bg="#172554",
                 fg="white", font=("Tahoma", 10)).pack()
        self.password = tk.Entry(self.window, show="●", justify="center",
                                 font=("Tahoma", 16), relief="flat")
        self.password.pack(ipady=8, padx=55, fill="x", pady=10)
        self.password.bind("<Return>", lambda event: self.check())
        tk.Button(self.window, text="ورود به برنامه", command=self.check,
                  bg="#0ea5e9", fg="white", activebackground="#0284c7",
                  activeforeground="white", relief="flat", font=("Tahoma", 11, "bold"),
                  cursor="hand2").pack(fill="x", padx=55, ipady=8, pady=10)
        self.password.focus_set()

    def check(self):
        if self.password.get() == APP_PASSWORD:
            self.window.destroy()
            self.root.deiconify()
            self.on_success()
        else:
            self.password.delete(0, "end")
            messagebox.showerror("رمز نادرست", "رمز ورود صحیح نیست.", parent=self.window)


class HamFileApp:
    def __init__(self, root):
        self.root = root
        self.root.title("هم‌فایل | HamFile")
        self.root.geometry("1050x720")
        self.root.minsize(900, 630)
        self.root.configure(bg="#f1f5f9")
        self.config = load_config()
        if not self.config.get("shared_secret"):
            self.config["shared_secret"] = secrets.token_urlsafe(32)
            save_config(self.config)
        init_db()
        self.events = queue.Queue()
        self.files = []
        self.receiver = None
        self.progress_by_host = {}
        self._style()
        self._build()
        self.root.after(150, self._poll)
        self.refresh_history()
        self.root.protocol("WM_DELETE_WINDOW", self.close)

    def _style(self):
        style = ttk.Style()
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        style.configure("TNotebook", background="#f1f5f9", borderwidth=0)
        style.configure("TNotebook.Tab", padding=(22, 12), font=("Tahoma", 10, "bold"),
                        background="#dbeafe", foreground="#1e3a8a")
        style.map("TNotebook.Tab", background=[("selected", "#ffffff")],
                  foreground=[("selected", "#0369a1")])
        style.configure("Treeview", rowheight=31, font=("Tahoma", 9),
                        background="white", fieldbackground="white")
        style.configure("Treeview.Heading", font=("Tahoma", 9, "bold"),
                        background="#e0f2fe", foreground="#0c4a6e")
        style.configure("Ham.Horizontal.TProgressbar", troughcolor="#dbeafe",
                        background="#06b6d4", thickness=18)

    def _build(self):
        header = tk.Frame(self.root, bg="#172554", height=92)
        header.pack(fill="x")
        header.pack_propagate(False)
        tk.Label(header, text="هم‌فایل", fg="white", bg="#172554",
                 font=("Tahoma", 23, "bold")).pack(side="right", padx=26, pady=(13, 0))
        tk.Label(header, text="ارسال سریع و مستقیم فایل در شبکه اداره",
                 fg="#bfdbfe", bg="#172554", font=("Tahoma", 10)).pack(side="right", padx=10, pady=(25, 0))
        tk.Label(header, text="LAN  •  امن  •  ساده", fg="#67e8f9", bg="#172554",
                 font=("Tahoma", 9, "bold")).pack(side="left", padx=25, pady=28)

        self.tabs = ttk.Notebook(self.root)
        self.tabs.pack(fill="both", expand=True, padx=18, pady=16)
        self.send_tab = tk.Frame(self.tabs, bg="#f8fafc")
        self.receive_tab = tk.Frame(self.tabs, bg="#f8fafc")
        self.contacts_tab = tk.Frame(self.tabs, bg="#f8fafc")
        self.history_tab = tk.Frame(self.tabs, bg="#f8fafc")
        self.settings_tab = tk.Frame(self.tabs, bg="#f8fafc")
        self.tabs.add(self.send_tab, text="ارسال فایل")
        self.tabs.add(self.receive_tab, text="دریافت فایل")
        self.tabs.add(self.contacts_tab, text="دفترچه IP")
        self.tabs.add(self.history_tab, text="تاریخچه")
        self.tabs.add(self.settings_tab, text="تنظیمات")
        self._build_send()
        self._build_receive()
        self._build_contacts()
        self._build_history()
        self._build_settings()

    def _section(self, parent, title, subtitle=""):
        tk.Label(parent, text=title, bg="#f8fafc", fg="#0f172a",
                 font=("Tahoma", 14, "bold")).pack(anchor="e", padx=22, pady=(20, 4))
        if subtitle:
            tk.Label(parent, text=subtitle, bg="#f8fafc", fg="#64748b",
                     font=("Tahoma", 9)).pack(anchor="e", padx=23, pady=(0, 12))

    def _build_send(self):
        self._section(self.send_tab, "ارسال فایل", "یک یا چند فایل انتخاب کن و IP مقصدها را وارد کن؛ ارسال گروهی هم پشتیبانی می‌شود.")
        bar = tk.Frame(self.send_tab, bg="#e0f2fe", padx=14, pady=12)
        bar.pack(fill="x", padx=22, pady=5)
        tk.Button(bar, text="＋ انتخاب فایل‌ها", command=self.pick_files, bg="#0284c7",
                  fg="white", relief="flat", font=("Tahoma", 10, "bold"),
                  cursor="hand2").pack(side="right", ipady=5, ipadx=8)
        self.file_label = tk.Label(bar, text="هنوز فایلی انتخاب نشده", bg="#e0f2fe",
                                   fg="#075985", font=("Tahoma", 9))
        self.file_label.pack(side="right", padx=14)
        tk.Label(self.send_tab, text="IP مقصدها (با کاما یا خط جدید جدا کن):",
                 bg="#f8fafc", fg="#334155", font=("Tahoma", 10, "bold")).pack(anchor="e", padx=24, pady=(18, 5))
        self.hosts = tk.Text(self.send_tab, height=3, font=("Consolas", 12),
                             relief="solid", bd=1, wrap="word")
        self.hosts.pack(fill="x", padx=22)
        tk.Label(self.send_tab, text="محدوده‌های مجاز: 10.102.62.x  و  10.102.162.x",
                 bg="#f8fafc", fg="#64748b", font=("Tahoma", 9)).pack(anchor="e", padx=24, pady=6)
        actions = tk.Frame(self.send_tab, bg="#f8fafc")
        actions.pack(fill="x", padx=22, pady=8)
        self.connect_button = tk.Button(actions, text="بررسی اتصال", command=self.start_connection_check,
                                        bg="#0d9488", fg="white", relief="flat",
                                        font=("Tahoma", 10, "bold"), cursor="hand2")
        self.connect_button.pack(side="right", padx=6, ipady=8, ipadx=12)
        self.send_button = tk.Button(actions, text="ارسال به مقصدها  ➜", command=self.start_send,
                                     bg="#16a34a", fg="white", relief="flat",
                                     font=("Tahoma", 11, "bold"), cursor="hand2")
        self.send_button.pack(side="right", ipady=8, ipadx=14)
        self.progress_text = tk.Label(actions, text="آماده ارسال", bg="#f8fafc",
                                      fg="#475569", font=("Tahoma", 9))
        self.progress_text.pack(side="left", padx=10)
        self.progress = ttk.Progressbar(self.send_tab, style="Ham.Horizontal.TProgressbar",
                                        mode="determinate", maximum=100)
        self.progress.pack(fill="x", padx=22, pady=(5, 3))
        self.send_log = tk.Text(self.send_tab, height=10, state="disabled",
                                font=("Tahoma", 9), bg="#0f172a", fg="#d1fae5",
                                insertbackground="white", relief="flat")
        self.send_log.pack(fill="both", expand=True, padx=22, pady=(12, 18))

    def pick_files(self):
        chosen = filedialog.askopenfilenames(title="انتخاب فایل برای ارسال")
        if chosen:
            self.files = list(chosen)
            self.file_label.config(text="{} فایل انتخاب شد".format(len(self.files)))

    def log_send(self, line):
        self.send_log.configure(state="normal")
        self.send_log.insert("end", line + "\n")
        self.send_log.see("end")
        self.send_log.configure(state="disabled")

    def start_connection_check(self):
        hosts = [x.strip() for x in self.hosts.get("1.0", "end").replace("\\n", ",").split(",") if x.strip()]
        hosts = list(dict.fromkeys(hosts))
        invalid = [host for host in hosts if not allowed_target(host)]
        if invalid or not hosts:
            messagebox.showwarning("IP مقصد", "IP معتبر از محدوده شبکه اداره وارد کن.")
            return
        self.connect_button.config(state="disabled")
        self.progress_text.config(text="در حال بررسی اتصال مقصدها...")
        def worker():
            results = []
            for host in hosts:
                try:
                    check_connection(host, self.config["port"], self.config["shared_secret"])
                    results.append((host, True, "اتصال و احراز هویت موفق"))
                except Exception as exc:
                    results.append((host, False, str(exc) or exc.__class__.__name__))
            self.events.put(("connect_done", results))
        threading.Thread(target=worker, daemon=True).start()

    def start_send(self):
        hosts = [x.strip() for x in self.hosts.get("1.0", "end").replace("\n", ",").split(",") if x.strip()]
        hosts = list(dict.fromkeys(hosts))
        invalid = [host for host in hosts if not allowed_target(host)]
        if invalid:
            messagebox.showwarning("IP نامعتبر", "این IP خارج از محدوده‌های تعریف‌شده است:\n" + ", ".join(invalid))
            return
        if not hosts or not self.files:
            messagebox.showwarning("اطلاعات ناقص", "فایل و حداقل یک IP مقصد انتخاب کن.")
            return
        self.progress_by_host = {host: 0 for host in hosts}
        total = sum(os.path.getsize(path) for path in self.files) * len(hosts)
        self.total_work = max(1, total)
        self.progress["value"] = 0
        self.send_button.config(state="disabled")
        self.log_send("شروع ارسال به {} مقصد...".format(len(hosts)))
        def worker():
            def report(host, done, host_total):
                self.events.put(("progress", (host, done, host_total)))
            result = send_many(hosts, self.config["port"], self.files,
                               self.config["shared_secret"], report)
            self.events.put(("send_done", result))
        threading.Thread(target=worker, daemon=True).start()

    def _build_receive(self):
        self._section(self.receive_tab, "دریافت فایل", "برای دریافت، این برنامه باید باز باشد و دریافت فعال شده باشد.")
        panel = tk.Frame(self.receive_tab, bg="#ecfdf5", padx=25, pady=24)
        panel.pack(fill="x", padx=22, pady=20)
        self.receive_status = tk.Label(panel, text="● دریافت غیرفعال است",
                                       bg="#ecfdf5", fg="#b45309", font=("Tahoma", 14, "bold"))
        self.receive_status.pack(pady=8)
        row = tk.Frame(panel, bg="#ecfdf5")
        row.pack(pady=8)
        tk.Button(row, text="فعال‌سازی دریافت", command=self.start_receiver,
                  bg="#16a34a", fg="white", relief="flat", font=("Tahoma", 10, "bold"),
                  cursor="hand2").pack(side="right", padx=6, ipadx=10, ipady=7)
        tk.Button(row, text="توقف دریافت", command=self.stop_receiver,
                  bg="#ef4444", fg="white", relief="flat", font=("Tahoma", 10, "bold"),
                  cursor="hand2").pack(side="right", padx=6, ipadx=10, ipady=7)
        tk.Label(self.receive_tab, text="فایل‌های دریافتی در پوشه انتخاب‌شده در تنظیمات ذخیره می‌شوند.",
                 bg="#f8fafc", fg="#64748b", font=("Tahoma", 10)).pack(pady=10)

    def start_receiver(self):
        try:
            self.receiver = Receiver(self.config, lambda msg: self.events.put(("event", msg)))
            self.receiver.start()
            self.receive_status.config(text="● دریافت فعال است", fg="#15803d")
        except Exception as exc:
            messagebox.showerror("خطای دریافت", str(exc))

    def stop_receiver(self):
        if self.receiver:
            self.receiver.stop()
            self.receiver = None
        if hasattr(self, "receive_status"):
            self.receive_status.config(text="● دریافت غیرفعال است", fg="#b45309")

    def _build_contacts(self):
        self._section(self.contacts_tab, "دفترچه IP", "نام همکار و IP او را ذخیره کن؛ با انتخاب مخاطب، IP به فهرست مقصدها اضافه می‌شود.")
        cols = ("name", "ip")
        self.contacts = ttk.Treeview(self.contacts_tab, columns=cols, show="headings", height=11)
        self.contacts.heading("name", text="نام همکار")
        self.contacts.heading("ip", text="آدرس IP")
        self.contacts.column("name", width=300, anchor="center")
        self.contacts.column("ip", width=250, anchor="center")
        self.contacts.pack(fill="both", expand=True, padx=22, pady=12)
        row = tk.Frame(self.contacts_tab, bg="#f8fafc")
        row.pack(fill="x", padx=22, pady=(0, 10))
        for label, command, color in (("افزودن مخاطب", self.add_contact, "#0284c7"),
                                      ("ویرایش", self.edit_contact, "#d97706"),
                                      ("حذف", self.delete_contact, "#dc2626"),
                                      ("افزودن IP انتخابی به ارسال", self.use_contact, "#16a34a")):
            tk.Button(row, text=label, command=command, bg=color, fg="white",
                      relief="flat", font=("Tahoma", 9, "bold"), cursor="hand2").pack(side="right", padx=4, ipady=6, ipadx=6)
        self.refresh_contacts()

    def refresh_contacts(self):
        if not hasattr(self, "contacts"):
            return
        for item in self.contacts.get_children():
            self.contacts.delete(item)
        for index, contact in enumerate(self.config.get("contacts", [])):
            self.contacts.insert("", "end", iid=str(index), values=(contact.get("name", ""), contact.get("ip", "")))

    def _contact_dialog(self, title, name="", ip=""):
        dialog = tk.Toplevel(self.root)
        dialog.title(title)
        dialog.geometry("350x220")
        dialog.transient(self.root)
        dialog.grab_set()
        dialog.configure(bg="#f8fafc")
        tk.Label(dialog, text="نام همکار", bg="#f8fafc", font=("Tahoma", 10)).pack(anchor="e", padx=22, pady=(18, 4))
        name_var = tk.StringVar(value=name)
        tk.Entry(dialog, textvariable=name_var, justify="right", font=("Tahoma", 11)).pack(fill="x", padx=22)
        tk.Label(dialog, text="آدرس IP", bg="#f8fafc", font=("Tahoma", 10)).pack(anchor="e", padx=22, pady=(12, 4))
        ip_var = tk.StringVar(value=ip)
        tk.Entry(dialog, textvariable=ip_var, justify="center", font=("Consolas", 12)).pack(fill="x", padx=22)
        result = []
        def save():
            n, address = name_var.get().strip(), ip_var.get().strip()
            if not n or not allowed_target(address):
                messagebox.showwarning("اطلاعات نامعتبر", "نام را وارد کن و IP را از یکی از دو محدوده شبکه انتخاب کن.", parent=dialog)
                return
            result.append((n, address))
            dialog.destroy()
        tk.Button(dialog, text="ذخیره", command=save, bg="#0284c7", fg="white",
                  relief="flat", font=("Tahoma", 10, "bold")).pack(pady=16, ipadx=24, ipady=5)
        self.root.wait_window(dialog)
        return result[0] if result else None

    def add_contact(self):
        value = self._contact_dialog("افزودن مخاطب")
        if value:
            self.config.setdefault("contacts", []).append({"name": value[0], "ip": value[1]})
            save_config(self.config)
            self.refresh_contacts()

    def edit_contact(self):
        selected = self.contacts.selection()
        if not selected:
            return
        index = int(selected[0])
        old = self.config["contacts"][index]
        value = self._contact_dialog("ویرایش مخاطب", old.get("name", ""), old.get("ip", ""))
        if value:
            self.config["contacts"][index] = {"name": value[0], "ip": value[1]}
            save_config(self.config)
            self.refresh_contacts()

    def delete_contact(self):
        selected = self.contacts.selection()
        if not selected:
            return
        index = int(selected[0])
        del self.config["contacts"][index]
        save_config(self.config)
        self.refresh_contacts()

    def use_contact(self):
        selected = self.contacts.selection()
        if not selected:
            return
        contact = self.config["contacts"][int(selected[0])]
        current = self.hosts.get("1.0", "end").strip()
        values = [x.strip() for x in current.replace("\n", ",").split(",") if x.strip()]
        if contact["ip"] not in values:
            values.append(contact["ip"])
        self.hosts.delete("1.0", "end")
        self.hosts.insert("1.0", ", ".join(values))
        self.tabs.select(self.send_tab)

    def _build_history(self):
        self._section(self.history_tab, "تاریخچه انتقال‌ها", "گزارش آخرین ارسال‌ها و دریافت‌ها")
        cols = ("created_at", "direction", "peer", "filename", "size", "status")
        self.history = ttk.Treeview(self.history_tab, columns=cols, show="headings")
        headings = {"created_at": "زمان", "direction": "نوع", "peer": "IP طرف مقابل",
                    "filename": "نام فایل", "size": "حجم (بایت)", "status": "وضعیت"}
        for col in cols:
            self.history.heading(col, text=headings[col])
            self.history.column(col, width=130, anchor="center")
        self.history.pack(fill="both", expand=True, padx=20, pady=12)
        tk.Button(self.history_tab, text="به‌روزرسانی", command=self.refresh_history,
                  bg="#0284c7", fg="white", relief="flat").pack(anchor="e", padx=20, pady=8)

    def refresh_history(self):
        if not hasattr(self, "history"):
            return
        for item in self.history.get_children():
            self.history.delete(item)
        for row in get_history():
            self.history.insert("", "end", values=tuple(row[k] for k in
                ("created_at", "direction", "peer", "filename", "size", "status")))

    def _build_settings(self):
        self._section(self.settings_tab, "تنظیمات", "پورت و مسیر ذخیره فایل‌های دریافتی")
        self.port_var = tk.StringVar(value=str(self.config["port"]))
        self.secret_var = tk.StringVar(value=self.config["shared_secret"])
        self.folder_var = tk.StringVar(value=self.config["receive_dir"])
        self.allowed_var = tk.StringVar(value=self.config.get("allowed_senders", "10.102.62.0/24,10.102.162.0/24"))
        self._setting_entry(self.settings_tab, "پورت TCP", self.port_var)
        self._setting_entry(self.settings_tab, "رمز مشترک شبکه (باید در همه رایانه‌ها یکسان باشد)", self.secret_var)
        self._setting_entry(self.settings_tab, "پوشه دریافت", self.folder_var)
        self._setting_entry(self.settings_tab, "محدوده IPهای مجاز فرستنده", self.allowed_var)
        tk.Button(self.settings_tab, text="انتخاب پوشه دریافت", command=self.choose_folder,
                  bg="#0d9488", fg="white", relief="flat").pack(anchor="e", padx=22, pady=8)
        tk.Button(self.settings_tab, text="ذخیره تنظیمات", command=self.save_settings,
                  bg="#2563eb", fg="white", relief="flat", font=("Tahoma", 10, "bold")).pack(anchor="e", padx=22, pady=8)
        tk.Label(self.settings_tab, text="رمز ورود برنامه: 12345678  |  این رمز فقط قفل رابط کاربری است.",
                 bg="#f8fafc", fg="#475569", font=("Tahoma", 9, "bold")).pack(anchor="e", padx=22, pady=12)
        tk.Label(self.settings_tab, text="هشدار: نسخه فعلی هنوز TLS ندارد؛ برای شبکه داخلی مورد اعتماد استفاده شود.",
                 bg="#f8fafc", fg="#b91c1c", font=("Tahoma", 9, "bold")).pack(anchor="e", padx=22, pady=4)

    def _setting_entry(self, parent, label, var):
        tk.Label(parent, text=label, bg="#f8fafc", fg="#334155",
                 font=("Tahoma", 9, "bold")).pack(anchor="e", padx=22, pady=(12, 3))
        tk.Entry(parent, textvariable=var, justify="right", width=78,
                 font=("Tahoma", 10)).pack(anchor="e", padx=22)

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
                raise ValueError("رمز مشترک شبکه باید حداقل 16 نویسه داشته باشد.")
            self.config.update({"port": port, "shared_secret": self.secret_var.get(),
                                "receive_dir": self.folder_var.get(),
                                "allowed_senders": self.allowed_var.get()})
            save_config(self.config)
            messagebox.showinfo("تنظیمات", "تنظیمات ذخیره شد. اگر دریافت فعال است، آن را متوقف و دوباره فعال کن.")
        except ValueError as exc:
            messagebox.showerror("تنظیمات نامعتبر", str(exc))

    @staticmethod
    def _format_size(size):
        value = float(size)
        for unit in ("بایت", "کیلوبایت", "مگابایت", "گیگابایت"):
            if value < 1024 or unit == "گیگابایت":
                return "{:.1f} {}".format(value, unit)
            value /= 1024

    def show_incoming_request(self, request):
        approval = request["approval"]
        window = tk.Toplevel(self.root)
        window.title("درخواست دریافت فایل")
        window.geometry("500x390")
        window.resizable(False, False)
        window.transient(self.root)
        window.configure(bg="#f8fafc")
        window.protocol("WM_DELETE_WINDOW", lambda: reject())

        def finish(accepted):
            if approval["event"].is_set():
                return
            approval["accepted"] = accepted
            approval["event"].set()
            try:
                window.destroy()
            except tk.TclError:
                pass

        def reject():
            finish(False)

        tk.Label(window, text="فایل جدید برای شما ارسال شده است",
                 bg="#f8fafc", fg="#0f172a",
                 font=("Tahoma", 15, "bold")).pack(pady=(22, 8))
        tk.Label(window, text="فرستنده: {}".format(request["peer"]),
                 bg="#f8fafc", fg="#334155",
                 font=("Tahoma", 10)).pack(anchor="e", padx=25, pady=4)

        listing = tk.Frame(window, bg="white", bd=1, relief="solid")
        listing.pack(fill="both", expand=True, padx=22, pady=12)
        for item in request["files"]:
            line = "{}  |  {}".format(item["name"], self._format_size(item["size"]))
            tk.Label(listing, text=line, bg="white", fg="#1e293b",
                     font=("Tahoma", 9), anchor="e", justify="right",
                     wraplength=430).pack(fill="x", padx=12, pady=7)
        tk.Label(window, text="حجم کل: {}".format(self._format_size(request["total_size"])),
                 bg="#f8fafc", fg="#475569",
                 font=("Tahoma", 10, "bold")).pack(anchor="e", padx=25, pady=3)

        actions = tk.Frame(window, bg="#f8fafc")
        actions.pack(fill="x", padx=22, pady=(8, 20))
        tk.Button(actions, text="دانلود فایل", command=lambda: finish(True),
                  bg="#16a34a", fg="white", activebackground="#15803d",
                  relief="flat", font=("Tahoma", 11, "bold"),
                  cursor="hand2").pack(side="right", ipadx=20, ipady=9)
        tk.Button(actions, text="رد درخواست", command=reject,
                  bg="#dc2626", fg="white", activebackground="#b91c1c",
                  relief="flat", font=("Tahoma", 10, "bold"),
                  cursor="hand2").pack(side="right", padx=10, ipadx=14, ipady=9)
        window.grab_set()
        window.focus_force()

    def _poll(self):
        try:
            while True:
                kind, payload = self.events.get_nowait()
                if kind == "event":
                    if isinstance(payload, dict) and payload.get("type") == "incoming_request":
                        self.show_incoming_request(payload)
                    else:
                        self.receive_status.config(text="● " + payload, fg="#15803d")
                        if isinstance(payload, str) and payload.startswith("فایل دریافت شد"):
                            self.root.bell()
                            messagebox.showinfo("دریافت فایل", payload)
                            self.refresh_history()
                elif kind == "progress":
                    host, done, host_total = payload
                    self.progress_by_host[host] = done
                    total_done = sum(self.progress_by_host.values())
                    percent = min(100, total_done * 100.0 / self.total_work)
                    self.progress["value"] = percent
                    self.progress_text.config(text="پیشرفت کلی: {:.1f}%".format(percent))
                elif kind == "connect_done":
                    self.connect_button.config(state="normal")
                    for host, ok, detail in payload:
                        self.log_send("{} : {}".format(host, "متصل" if ok else "عدم اتصال"))
                        self.log_send("  " + detail)
                    if all(item[1] for item in payload):
                        self.progress_text.config(text="اتصال همه مقصدها تأیید شد")
                    else:
                        self.progress_text.config(text="بررسی اتصال پایان یافت؛ بعضی مقصدها در دسترس نیستند")
                elif kind == "send_done":
                    self.send_button.config(state="normal")
                    for host, ok, result in payload:
                        self.log_send("{} : {}".format(host, "موفق" if ok else "ناموفق"))
                        if not ok:
                            self.log_send("  " + str(result))
                    if all(item[1] for item in payload):
                        self.progress["value"] = 100
                        self.progress_text.config(text="ارسال به همه مقصدها کامل شد")
                    else:
                        self.progress_text.config(text="ارسال پایان یافت؛ بعضی مقصدها ناموفق بودند")
                    self.refresh_history()
        except queue.Empty:
            pass
        self.root.after(150, self._poll)

    def close(self):
        self.stop_receiver()
        self.root.destroy()


def main():
    root = tk.Tk()
    root.withdraw()
    def launch():
        HamFileApp(root)
    LoginWindow(root, launch)
    root.mainloop()
