using System;
using System.Drawing;
using System.Windows.Forms;

namespace HamFilePrototype
{
    internal static class Program
    {
        [STAThread]
        private static void Main()
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new PrototypeForm());
        }
    }

    internal sealed class PrototypeForm : Form
    {
        public PrototypeForm()
        {
            Text = "هم‌فایل | HamFile — آزمون حجم و سازگاری";
            StartPosition = FormStartPosition.CenterScreen;
            MinimumSize = new Size(720, 480);
            Size = new Size(900, 600);
            RightToLeft = RightToLeft.Yes;
            RightToLeftLayout = true;
            Font = new Font("Tahoma", 9F);
            BackColor = Color.FromArgb(248, 250, 252);

            var header = new Label
            {
                Dock = DockStyle.Top,
                Height = 76,
                Text = "هم‌فایل\r\nآزمون اولیه نسخه C# با .NET Framework 4.8",
                TextAlign = ContentAlignment.MiddleCenter,
                ForeColor = Color.White,
                BackColor = Color.FromArgb(23, 37, 84),
                Font = new Font("Tahoma", 14F, FontStyle.Bold)
            };
            Controls.Add(header);

            var info = new Label
            {
                Dock = DockStyle.Fill,
                Text = "این فقط نمونه آزمایشی برای سنجش حجم فایل اجرایی و اجرای برنامه روی ویندوزهای هدف است.\r\nهنوز قابلیت ارسال و دریافت فایل در این نمونه پیاده‌سازی نشده است.",
                TextAlign = ContentAlignment.MiddleCenter,
                Padding = new Padding(30),
                Font = new Font("Tahoma", 11F)
            };
            Controls.Add(info);
        }
    }
}
