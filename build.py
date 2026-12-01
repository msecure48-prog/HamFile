import os
import shutil
import subprocess
import sys


def main():
    if sys.platform != "win32":
        raise SystemExit("ساخت فایل EXE باید در ویندوز انجام شود.")
    try:
        import PyInstaller  # noqa
    except ImportError:
        raise SystemExit("ابتدا نصب کنید: python -m pip install pyinstaller==5.13.2")
    for folder in ("build", "dist"):
        if os.path.isdir(folder):
            shutil.rmtree(folder)
    subprocess.check_call([
        sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean",
        "--onedir", "--windowed", "--name", "HamFile", "run_hamfile.py"
    ])
    print("خروجی: dist\\HamFile\\HamFile.exe")
    print("کل پوشه dist\\HamFile را منتقل کنید.")


if __name__ == "__main__":
    main()
