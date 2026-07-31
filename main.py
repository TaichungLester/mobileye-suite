from pathlib import Path
import tkinter as tk

from me8_monitor.ui import MonitorUI


def main() -> None:
    project_root = Path(__file__).resolve().parent
    root = tk.Tk()
    MonitorUI(root, project_root)
    root.mainloop()


if __name__ == "__main__":
    main()
