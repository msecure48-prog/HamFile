import os
import shutil
import subprocess
import sys


def main():
    if sys.platform != "win32":
        raise SystemExit("Build must run on Windows.")
    try:
        import PyInstaller  # noqa: F401
    except ImportError:
        raise SystemExit("Install first: python -m pip install pyinstaller==5.13.2")
    for folder in ("build", "dist"):
        if os.path.isdir(folder):
            shutil.rmtree(folder)
    subprocess.check_call([
        sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean",
        "--onefile", "--windowed", "--name", "HamFile",
        "--strip", "run_hamfile.py"
    ])
    print("Build complete: dist/HamFile.exe")


if __name__ == "__main__":
    main()
