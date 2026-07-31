from __future__ import annotations

import json
import math
import os
import queue
import time
import webbrowser
from pathlib import Path
from typing import Any, Callable

import tkinter as tk
from tkinter import filedialog, messagebox, simpledialog, ttk

from . import __version__
from .core import DbcRegistry, DecodedFrame, EntityState, ME8State
from .sources import PythonCanSource, ReplaySource, SerialTextSource, SourceBase, TailFileSource

APP_TITLE = "Mobileye ME8 Output Monitor System"
SUPPORT_URL = "https://www.mobileye.com/support/"

CLASS_NAMES = {
    0: "Car",
    1: "Truck",
    2: "Bike",
    3: "Bicycle",
    4: "Pedestrian",
    5: "General Object",
    6: "Animal",
    7: "Uncertain Vehicle",
}
LANE_NAMES = {
    0: "Next Left",
    1: "Left",
    2: "Ego",
    3: "Right",
    4: "Next Right",
    5: "Not assigned",
}
MOTION_NAMES = {0: "Unknown", 1: "Moving", 2: "Stationary", 3: "Stopped", 4: "Moving Slowly"}


def numeric(entity: EntityState, prefix: str, default: Any = None) -> Any:
    for key, value in entity.values.items():
        if key.lower().startswith(prefix.lower()):
            return value
    return default


def display(entity: EntityState, prefix: str, default: str = "-") -> str:
    for key, value in entity.display.items():
        if key.lower().startswith(prefix.lower()):
            return str(value)
    value = numeric(entity, prefix, None)
    return default if value is None else str(value)


def fmt(value: Any, digits: int = 2, suffix: str = "") -> str:
    if value is None:
        return "-"
    if isinstance(value, float):
        return f"{value:.{digits}f}{suffix}"
    return f"{value}{suffix}"


class MetricCard(ttk.Frame):
    def __init__(self, parent, title: str, width: int = 16):
        super().__init__(parent, padding=8, relief="ridge")
        self.title = ttk.Label(self, text=title, anchor="center")
        self.title.pack(fill="x")
        self.value = ttk.Label(self, text="-", anchor="center", font=("Microsoft JhengHei UI", 18, "bold"), width=width)
        self.value.pack(fill="both", expand=True, pady=(4, 0))

    def set(self, value: str) -> None:
        self.value.configure(text=value)


class Indicator(ttk.Frame):
    def __init__(self, parent, text: str):
        super().__init__(parent, padding=(6, 4), relief="ridge")
        self.label = tk.Label(self, text=text, width=13, padx=4, pady=5, bg="#d9d9d9")
        self.label.pack(fill="both", expand=True)

    def set(self, active: bool, warning: bool = False, text: str | None = None) -> None:
        if text is not None:
            self.label.configure(text=text)
        if active:
            self.label.configure(bg="#ff8a80" if warning else "#b9f6ca")
        else:
            self.label.configure(bg="#e0e0e0")


class RoadCanvas(tk.Canvas):
    def __init__(self, parent, state: ME8State, **kwargs):
        super().__init__(parent, background="#24282e", highlightthickness=0, **kwargs)
        self.state = state
        self.max_distance = 120.0
        self.lat_range = 14.0
        self.bind("<Configure>", lambda _e: self.redraw())

    def xy(self, lateral: float, longitudinal: float) -> tuple[float, float]:
        width = max(self.winfo_width(), 1)
        height = max(self.winfo_height(), 1)
        margin_x = 42
        margin_y = 28
        x = margin_x + (lateral + self.lat_range) / (2 * self.lat_range) * (width - 2 * margin_x)
        y = height - margin_y - longitudinal / self.max_distance * (height - 2 * margin_y)
        return x, y

    def draw_lane(self, entity: EntityState, color: str, width: int = 2, dash: tuple[int, int] | None = None):
        c0 = numeric(entity, "LH_C0", numeric(entity, "Adjacent_Line_C0", None))
        c1 = numeric(entity, "LH_C1", numeric(entity, "Adjacent_Line_C1", 0.0))
        c2 = numeric(entity, "LH_C2", numeric(entity, "Adjacent_Line_C2", 0.0))
        c3 = numeric(entity, "LH_C3", numeric(entity, "Adjacent_Line_C3", 0.0))
        end = numeric(entity, "LH_VR_End", numeric(entity, "Adjacent_View_Range_End", self.max_distance))
        start = numeric(entity, "LH_VR_Start", numeric(entity, "Adjacent_View_Range_Start", 0.0))
        if c0 is None:
            return
        try:
            start_f = max(0.0, float(start or 0.0))
            end_f = min(self.max_distance, max(start_f + 1, float(end or self.max_distance)))
            coeffs = [float(c0), float(c1 or 0), float(c2 or 0), float(c3 or 0)]
        except (ValueError, TypeError):
            return
        points: list[float] = []
        steps = 60
        for i in range(steps + 1):
            longitudinal = start_f + (end_f - start_f) * i / steps
            lateral = coeffs[0] + coeffs[1] * longitudinal + coeffs[2] * longitudinal**2 + coeffs[3] * longitudinal**3
            x, y = self.xy(lateral, longitudinal)
            points.extend((x, y))
        if len(points) >= 4:
            self.create_line(*points, fill=color, width=width, dash=dash, smooth=True)

    def redraw(self):
        self.delete("all")
        w = self.winfo_width()
        h = self.winfo_height()
        if w < 50 or h < 50:
            return

        # Distance grid and center line.
        for distance in range(0, int(self.max_distance) + 1, 20):
            x1, y = self.xy(-self.lat_range, distance)
            x2, _ = self.xy(self.lat_range, distance)
            self.create_line(x1, y, x2, y, fill="#3d434b", dash=(2, 5))
            self.create_text(8, y, text=f"{distance} m", fill="#aeb4bc", anchor="w", font=("Arial", 8))
        x0, y0 = self.xy(0, 0)
        _, y1 = self.xy(0, self.max_distance)
        self.create_line(x0, y0, x0, y1, fill="#666c75", dash=(10, 8))

        # Lanes.
        self.draw_lane(self.state.host_lanes["left"], "#f5f5f5", 3)
        self.draw_lane(self.state.host_lanes["right"], "#f5f5f5", 3)
        for entity in self.state.adjacent_lanes.values():
            self.draw_lane(entity, "#9fa8da", 2, (8, 5))

        # Host vehicle.
        hx, hy = self.xy(0, 0)
        self.create_polygon(hx - 13, hy + 5, hx + 13, hy + 5, hx + 10, hy - 30, hx - 10, hy - 30,
                            fill="#42a5f5", outline="#bbdefb", width=2)
        self.create_text(hx, hy - 12, text="HOST", fill="white", font=("Arial", 8, "bold"))
        speed = self.state.first(self.state.vehicle, "speed", default=None)
        try:
            speed_text = f"本車 {float(speed):.0f} km/h" if speed is not None else "本車 -- km/h"
        except (TypeError, ValueError):
            speed_text = "本車 -- km/h"
        speed_y = hy - 45
        self.create_rectangle(
            hx - 52,
            speed_y - 10,
            hx + 52,
            speed_y + 10,
            fill="#102a43",
            outline="#64b5f6",
        )
        self.create_text(
            hx,
            speed_y,
            text=speed_text,
            fill="white",
            font=("Microsoft JhengHei UI", 10, "bold"),
        )

        cipv_id = self.state.first(self.state.object_header, "VD_CIPV_ID", default=None)
        for slot, entity in self.state.active_objects():
            lateral = numeric(entity, "Lateral_Distance", 0.0)
            longitudinal = numeric(entity, "Long_Distance", numeric(entity, "Long_Distance_M", None))
            if longitudinal is None:
                continue
            try:
                lateral_f, longitudinal_f = float(lateral or 0), float(longitudinal)
            except (TypeError, ValueError):
                continue
            if not (0 <= longitudinal_f <= self.max_distance):
                continue
            class_code = numeric(entity, "Object_Class", -1)
            obj_id = numeric(entity, "Obj_ID", slot)
            x, y = self.xy(lateral_f, longitudinal_f)
            color = {
                0: "#64b5f6", 1: "#90caf9", 2: "#ab47bc", 3: "#7e57c2",
                4: "#ef5350", 5: "#ffca28", 6: "#8d6e63", 7: "#b0bec5",
            }.get(class_code, "#cfd8dc")
            outline = "#ff1744" if cipv_id is not None and obj_id == cipv_id else "#ffffff"
            width_m = numeric(entity, "OBJ_Width", 1.8) or 1.8
            length_m = numeric(entity, "OBJ_Length", 4.0) or 4.0
            pixel_w = max(10, min(36, float(width_m) * 8))
            pixel_h = max(10, min(32, float(length_m) * 4))
            self.create_rectangle(x - pixel_w / 2, y - pixel_h / 2, x + pixel_w / 2, y + pixel_h / 2,
                                  fill=color, outline=outline, width=3 if outline == "#ff1744" else 1)
            label = f"{obj_id}:{CLASS_NAMES.get(class_code, class_code)}\n{longitudinal_f:.1f}m"
            self.create_text(x, y - pixel_h / 2 - 12, text=label, fill="white", font=("Arial", 8), justify="center")

        for slot, entity in self.state.active_hazards():
            lateral = numeric(entity, "HZD_Lateral_Position", 0.0)
            longitudinal = numeric(entity, "HZD_Longitudinal_Position", None)
            if longitudinal is None:
                continue
            try:
                x, y = self.xy(float(lateral or 0), float(longitudinal))
            except (TypeError, ValueError):
                continue
            size = 9
            self.create_polygon(x, y - size, x + size, y, x, y + size, x - size, y,
                                fill="#ff7043", outline="white")
            probability = numeric(entity, "HZD_ExistenceProb", 0)
            self.create_text(x, y - 18, text=f"HZD {slot} {float(probability):.2f}", fill="#ffccbc", font=("Arial", 8))

        self.create_text(w - 10, 10, text="ME8 top view", fill="#b0bec5", anchor="ne")


class MonitorUI:
    def __init__(self, root: tk.Tk, project_root: Path):
        self.root = root
        self.project_root = project_root
        self.config_path = project_root / "config.json"
        self.config = self.load_config()
        self.events: queue.Queue = queue.Queue(maxsize=20000)
        self.decoder = DbcRegistry()
        self.state = ME8State()
        self.source: SourceBase | None = None
        self.last_ui_refresh = 0.0
        self.last_raw_history_count = 0
        self.start_wall = time.monotonic()
        self.frames_since_rate = 0
        self.last_rate_wall = time.monotonic()
        self.frame_rate = 0.0

        self.root.title(f"{APP_TITLE} v{__version__}")
        self.root.geometry(self.config.get("geometry", "1480x900"))
        self.root.minsize(1100, 720)
        self.root.protocol("WM_DELETE_WINDOW", self.on_close)

        self.status_var = tk.StringVar(value="停止")
        self.source_var = tk.StringVar(value="未連線")
        self.dbc_var = tk.StringVar(value="DBC 未載入")
        self.progress_var = tk.DoubleVar(value=0)
        self.replay_speed_var = tk.StringVar(value="1.0x")
        self.loop_replay_var = tk.BooleanVar(value=bool(self.config.get("loop_replay", False)))
        self.interface_var = tk.StringVar(value=self.config.get("interface", "slcan"))
        self.channel_var = tk.StringVar(value=self.config.get("channel", "COM3"))
        self.bitrate_var = tk.StringVar(value=str(self.config.get("bitrate", 500000)))
        self.serial_baud_var = tk.StringVar(value=str(self.config.get("serial_baud", 115200)))

        self.configure_style()
        self.build_menu()
        self.build_toolbar()
        self.build_notebook()
        self.build_statusbar()
        self.load_default_dbc()

        self.root.after(20, self.poll_events)
        self.root.after(100, self.refresh_ui)

    def configure_style(self):
        style = ttk.Style(self.root)
        available = style.theme_names()
        if "vista" in available:
            style.theme_use("vista")
        style.configure("Treeview", rowheight=25, font=("Microsoft JhengHei UI", 9))
        style.configure("Treeview.Heading", font=("Microsoft JhengHei UI", 9, "bold"))
        style.configure("TNotebook.Tab", padding=(12, 7))

    def load_config(self) -> dict[str, Any]:
        default = {
            "document_root": str(self.project_root),
            "interface": "slcan",
            "channel": "COM3",
            "bitrate": 500000,
            "serial_baud": 115200,
            "loop_replay": False,
            "geometry": "1480x900",
        }
        try:
            if self.config_path.exists():
                default.update(json.loads(self.config_path.read_text(encoding="utf-8")))
        except Exception:
            pass
        return default

    def save_config(self):
        self.config.update({
            "interface": self.interface_var.get(),
            "channel": self.channel_var.get(),
            "bitrate": int(self.bitrate_var.get() or 500000),
            "serial_baud": int(self.serial_baud_var.get() or 115200),
            "loop_replay": self.loop_replay_var.get(),
            "geometry": self.root.geometry(),
        })
        self.config_path.write_text(json.dumps(self.config, ensure_ascii=False, indent=2), encoding="utf-8")

    def build_menu(self):
        menu = tk.Menu(self.root)
        file_menu = tk.Menu(menu, tearoff=False)
        file_menu.add_command(label="開啟 EyeCAN 文字檔並重播…", command=self.open_replay)
        file_menu.add_command(label="追蹤持續寫入的文字檔…", command=self.open_tail)
        file_menu.add_separator()
        file_menu.add_command(label="載入 DBC 資料夾…", command=self.choose_dbc_folder)
        file_menu.add_command(label="匯出目前狀態 JSON…", command=self.export_snapshot)
        file_menu.add_separator()
        file_menu.add_command(label="停止資料來源", command=self.stop_source)
        file_menu.add_command(label="離開", command=self.on_close)
        menu.add_cascade(label="檔案", menu=file_menu)

        source_menu = tk.Menu(menu, tearoff=False)
        source_menu.add_command(label="連線 Python-CAN / USB-CAN…", command=self.connect_python_can)
        source_menu.add_command(label="連線序列埠文字…", command=self.connect_serial_text)
        source_menu.add_command(label="暫停 / 繼續", command=self.toggle_pause)
        menu.add_cascade(label="資料來源", menu=source_menu)

        window_menu = tk.Menu(menu, tearoff=False)
        window_menu.add_command(label="開啟道路視圖視窗", command=self.open_road_window)
        window_menu.add_command(label="開啟 Objects 視窗", command=self.open_objects_window)
        window_menu.add_command(label="開啟 Raw CAN 視窗", command=self.open_raw_window)
        menu.add_cascade(label="視窗", menu=window_menu)

        help_menu = tk.Menu(menu, tearoff=False)
        help_menu.add_command(label="開啟 Mobileye Support", command=lambda: webbrowser.open(SUPPORT_URL))
        help_menu.add_command(label="開啟文件資料夾", command=self.open_document_folder)
        help_menu.add_command(label="關於", command=lambda: messagebox.showinfo("關於", f"{APP_TITLE}\nVersion {__version__}\nRead-only CAN monitor"))
        menu.add_cascade(label="說明", menu=help_menu)
        self.root.config(menu=menu)

    def build_toolbar(self):
        bar = ttk.Frame(self.root, padding=7)
        bar.pack(fill="x")
        ttk.Button(bar, text="開啟 Log", command=self.open_replay).pack(side="left", padx=2)
        ttk.Button(bar, text="Tail Log", command=self.open_tail).pack(side="left", padx=2)
        ttk.Button(bar, text="連線 CAN", command=self.connect_python_can).pack(side="left", padx=2)
        ttk.Button(bar, text="暫停/繼續", command=self.toggle_pause).pack(side="left", padx=2)
        ttk.Button(bar, text="停止", command=self.stop_source).pack(side="left", padx=2)
        ttk.Button(bar, text="清除狀態", command=self.clear_state).pack(side="left", padx=2)
        ttk.Separator(bar, orient="vertical").pack(side="left", fill="y", padx=8)
        ttk.Label(bar, text="重播速度").pack(side="left")
        speed = ttk.Combobox(bar, textvariable=self.replay_speed_var, width=7, state="readonly",
                             values=["0.1x", "0.25x", "0.5x", "1.0x", "2.0x", "5.0x", "10.0x", "Max"])
        speed.pack(side="left", padx=4)
        speed.bind("<<ComboboxSelected>>", lambda _e: self.update_replay_speed())
        ttk.Checkbutton(
            bar,
            text="循環重播",
            variable=self.loop_replay_var,
            command=self.update_replay_loop,
        ).pack(side="left", padx=(4, 0))
        ttk.Progressbar(bar, variable=self.progress_var, maximum=1.0, length=180).pack(side="left", padx=8)
        ttk.Label(bar, textvariable=self.dbc_var).pack(side="right", padx=5)

    def build_notebook(self):
        self.notebook = ttk.Notebook(self.root)
        self.notebook.pack(fill="both", expand=True, padx=7, pady=(0, 5))

        self.dashboard_tab = ttk.Frame(self.notebook, padding=8)
        self.road_tab = ttk.Frame(self.notebook, padding=4)
        self.objects_tab = ttk.Frame(self.notebook, padding=5)
        self.hazards_tab = ttk.Frame(self.notebook, padding=5)
        self.lanes_tab = ttk.Frame(self.notebook, padding=5)
        self.standard_tab = ttk.Frame(self.notebook, padding=8)
        self.system_tab = ttk.Frame(self.notebook, padding=8)
        self.raw_tab = ttk.Frame(self.notebook, padding=5)
        self.signals_tab = ttk.Frame(self.notebook, padding=5)

        tabs = [
            (self.dashboard_tab, "總覽"), (self.road_tab, "道路圖形"), (self.objects_tab, "Objects"),
            (self.hazards_tab, "Hazards"), (self.lanes_tab, "Lanes"), (self.standard_tab, "警示/車身/TSR"),
            (self.system_tab, "Failsafe/System"), (self.raw_tab, "Raw CAN"), (self.signals_tab, "Signal Browser"),
        ]
        for tab, title in tabs:
            self.notebook.add(tab, text=title)

        self.build_dashboard(self.dashboard_tab)
        self.build_road(self.road_tab)
        self.build_objects(self.objects_tab)
        self.build_hazards(self.hazards_tab)
        self.build_lanes(self.lanes_tab)
        self.build_standard(self.standard_tab)
        self.build_system(self.system_tab)
        self.build_raw(self.raw_tab)
        self.build_signal_browser(self.signals_tab)

    def build_statusbar(self):
        bar = ttk.Frame(self.root, padding=(8, 4))
        bar.pack(fill="x", side="bottom")
        ttk.Label(bar, textvariable=self.source_var).pack(side="left")
        ttk.Label(bar, text=" | ").pack(side="left")
        ttk.Label(bar, textvariable=self.status_var).pack(side="left")
        ttk.Label(
            bar,
            text="僅供監看，不可作為車輛安全控制依據",
            foreground="#b71c1c",
        ).pack(side="left", padx=16)
        self.rate_label = ttk.Label(bar, text="0 fps")
        self.rate_label.pack(side="right")

    def build_dashboard(self, parent):
        cards = ttk.Frame(parent)
        cards.pack(fill="x")
        self.cards: dict[str, MetricCard] = {}
        for column, (key, title) in enumerate([
            ("speed", "車速"), ("headway", "Headway"), ("tsr", "速限標誌"),
            ("objects", "Objects"), ("hazards", "Hazards"), ("cipv", "CIPV ID"),
        ]):
            card = MetricCard(cards, title)
            card.grid(row=0, column=column, sticky="nsew", padx=3)
            cards.columnconfigure(column, weight=1)
            self.cards[key] = card

        warning_group = ttk.LabelFrame(parent, text="即時警示", padding=8)
        warning_group.pack(fill="x", pady=8)
        self.indicators: dict[str, Indicator] = {}
        for index, (key, title) in enumerate([
            ("fcw", "FCW"), ("pcw", "PCW / Ped DZ"), ("lldw", "Left LDW"),
            ("rldw", "Right LDW"), ("hmw", "HMW"), ("sli", "SLI"),
            ("failsafe", "Failsafe"), ("tamper", "Tamper"),
        ]):
            indicator = Indicator(warning_group, title)
            indicator.grid(row=index // 4, column=index % 4, sticky="nsew", padx=4, pady=4)
            warning_group.columnconfigure(index % 4, weight=1)
            self.indicators[key] = indicator

        lower = ttk.Panedwindow(parent, orient="horizontal")
        lower.pack(fill="both", expand=True)
        summary = ttk.LabelFrame(lower, text="偵測摘要", padding=8)
        vehicle = ttk.LabelFrame(lower, text="車身訊號", padding=8)
        lower.add(summary, weight=2)
        lower.add(vehicle, weight=1)
        self.summary_text = tk.Text(summary, height=12, wrap="word", state="disabled", font=("Microsoft JhengHei UI", 10))
        self.summary_text.pack(fill="both", expand=True)
        self.vehicle_labels = {}
        for row, (key, title) in enumerate([
            ("brake", "煞車"), ("left", "左方向燈"), ("right", "右方向燈"),
            ("wiper", "雨刷"), ("high", "遠光燈"), ("gyro", "Gyro"),
        ]):
            ttk.Label(vehicle, text=title).grid(row=row, column=0, sticky="w", padx=5, pady=5)
            label = ttk.Label(vehicle, text="-")
            label.grid(row=row, column=1, sticky="w", padx=5, pady=5)
            self.vehicle_labels[key] = label

    def build_road(self, parent):
        top = ttk.Frame(parent)
        top.pack(fill="x")
        ttk.Label(top, text="前視距離").pack(side="left")
        self.road_distance_var = tk.DoubleVar(value=120)
        scale = ttk.Scale(top, from_=40, to=200, variable=self.road_distance_var,
                          command=lambda _v: self.update_road_distance())
        scale.pack(side="left", fill="x", expand=True, padx=8)
        ttk.Button(top, text="另開視窗", command=self.open_road_window).pack(side="right")
        self.road_canvas = RoadCanvas(parent, self.state)
        self.road_canvas.pack(fill="both", expand=True, pady=(5, 0))

    def make_tree(self, parent, columns, headings, widths, *, tree_height: int = 18):
        container = ttk.Frame(parent)
        container.pack(fill="both", expand=True)
        tree = ttk.Treeview(container, columns=columns, show="headings", height=tree_height)
        for col, heading, width in zip(columns, headings, widths):
            tree.heading(col, text=heading)
            tree.column(col, width=width, minwidth=45, anchor="center")
        ybar = ttk.Scrollbar(container, orient="vertical", command=tree.yview)
        xbar = ttk.Scrollbar(container, orient="horizontal", command=tree.xview)
        tree.configure(yscrollcommand=ybar.set, xscrollcommand=xbar.set)
        tree.grid(row=0, column=0, sticky="nsew")
        ybar.grid(row=0, column=1, sticky="ns")
        xbar.grid(row=1, column=0, sticky="ew")
        container.rowconfigure(0, weight=1)
        container.columnconfigure(0, weight=1)
        return tree

    def build_objects(self, parent):
        top = ttk.Frame(parent)
        top.pack(fill="x", pady=(0, 4))
        ttk.Label(top, text="Object Class 5 = General Object；CAN 不會直接標示為三角錐或紙箱。") .pack(side="left")
        ttk.Button(top, text="另開視窗", command=self.open_objects_window).pack(side="right")
        columns = ("slot", "id", "cipv", "class", "lane", "long", "lat", "width", "length", "abs_speed",
                   "rel_long", "rel_lat", "acc", "motion", "category", "brake", "left", "right")
        headings = ("Slot", "Obj ID", "CIPV", "類別", "車道", "前方距離 m", "左右距離 m", "寬 m", "長 m",
                    "絕對速度 m/s", "相對縱速 m/s", "相對橫速 m/s", "加速度", "Motion", "Category", "煞車燈", "左燈", "右燈")
        widths = (50, 65, 55, 125, 95, 90, 90, 65, 65, 95, 100, 100, 75, 95, 125, 65, 55, 55)
        self.objects_tree = self.make_tree(parent, columns, headings, widths)
        self.objects_tree.tag_configure("general", background="#fff2a8")
        self.objects_tree.tag_configure("ped", background="#ffcdd2")
        self.objects_tree.tag_configure("cipv", background="#ffab91")

    def build_hazards(self, parent):
        top = ttk.Frame(parent)
        top.pack(fill="x", pady=(0, 4))
        self.hazard_header_label = ttk.Label(top, text="Hazards Header: -")
        self.hazard_header_label.pack(side="left")
        columns = ("slot", "id", "prob", "long", "lat", "vertical", "width", "height", "lat_std", "long_std", "age")
        headings = ("Slot", "Hazard ID", "存在機率", "前方距離 m", "左右位置 m", "垂直位置 m", "寬 m", "高 m", "Lat STD", "Long STD", "Age")
        widths = (55, 80, 85, 100, 100, 100, 75, 75, 80, 80, 75)
        self.hazards_tree = self.make_tree(parent, columns, headings, widths)
        self.hazards_tree.tag_configure("active", background="#ffe0b2")

    def build_lanes(self, parent):
        paned = ttk.Panedwindow(parent, orient="horizontal")
        paned.pack(fill="both", expand=True)
        table_frame = ttk.Frame(paned)
        canvas_frame = ttk.Frame(paned)
        paned.add(table_frame, weight=2)
        paned.add(canvas_frame, weight=2)
        columns = ("group", "side", "type", "confidence", "vr_start", "vr_end", "c0", "c1", "c2", "c3", "role")
        headings = ("Group", "Side/Slot", "Type", "Confidence", "VR Start", "VR End", "C0", "C1", "C2", "C3", "Role")
        widths = (85, 75, 105, 80, 75, 75, 80, 80, 80, 80, 150)
        self.lanes_tree = self.make_tree(table_frame, columns, headings, widths)
        self.lane_canvas = RoadCanvas(canvas_frame, self.state)
        self.lane_canvas.pack(fill="both", expand=True)

    def _make_key_value_panel(self, parent, title: str):
        frame = ttk.LabelFrame(parent, text=title, padding=8)
        tree = ttk.Treeview(frame, columns=("signal", "value"), show="headings")
        tree.heading("signal", text="Signal")
        tree.heading("value", text="Value")
        tree.column("signal", width=220, anchor="w")
        tree.column("value", width=180, anchor="w")
        tree.pack(fill="both", expand=True)
        return frame, tree

    def build_standard(self, parent):
        paned = ttk.Panedwindow(parent, orient="horizontal")
        paned.pack(fill="both", expand=True)
        f1, self.warning_tree = self._make_key_value_panel(paned, "0x700 Display & Warnings")
        f2, self.vehicle_tree = self._make_key_value_panel(paned, "0x760 Car Info")
        f3, self.tsr_tree = self._make_key_value_panel(paned, "0x727 TSR")
        paned.add(f1, weight=1)
        paned.add(f2, weight=1)
        paned.add(f3, weight=1)

    def build_system(self, parent):
        paned = ttk.Panedwindow(parent, orient="horizontal")
        paned.pack(fill="both", expand=True)
        f1, self.failsafe_tree = self._make_key_value_panel(paned, "0x690 Detailed Failsafes")
        f2, self.system_tree = self._make_key_value_panel(paned, "0x410-0x413 System Info")
        f3, self.header_tree = self._make_key_value_panel(paned, "Headers / Protocol")
        paned.add(f1, weight=1)
        paned.add(f2, weight=1)
        paned.add(f3, weight=1)

    def build_raw(self, parent):
        top = ttk.Frame(parent)
        top.pack(fill="x", pady=(0, 4))
        ttk.Button(top, text="另開視窗", command=self.open_raw_window).pack(side="right")
        ttk.Label(top, text="每個 CAN ID 顯示最新資料與估計頻率；下方保留最近 frames。") .pack(side="left")
        paned = ttk.Panedwindow(parent, orient="vertical")
        paned.pack(fill="both", expand=True)
        upper = ttk.Frame(paned)
        lower = ttk.Frame(paned)
        paned.add(upper, weight=2)
        paned.add(lower, weight=1)
        columns = ("id", "name", "dlc", "data", "count", "hz", "timestamp")
        headings = ("CAN ID", "Message", "DLC", "Data", "Count", "Hz", "Timestamp")
        widths = (75, 190, 50, 250, 80, 70, 110)
        self.raw_tree = self.make_tree(upper, columns, headings, widths, tree_height=12)
        self.raw_tree.bind("<<TreeviewSelect>>", self.show_raw_details)
        self.raw_text = tk.Text(lower, wrap="none", font=("Consolas", 9), height=10)
        self.raw_text.pack(fill="both", expand=True)

    def build_signal_browser(self, parent):
        top = ttk.Frame(parent)
        top.pack(fill="x", pady=(0, 4))
        ttk.Label(top, text="搜尋").pack(side="left")
        self.signal_filter_var = tk.StringVar()
        entry = ttk.Entry(top, textvariable=self.signal_filter_var, width=30)
        entry.pack(side="left", padx=5)
        entry.bind("<KeyRelease>", lambda _e: self.refresh_signal_browser())
        columns = ("id", "message", "signal", "value", "timestamp")
        headings = ("CAN ID", "Message", "Signal", "Value", "Timestamp")
        widths = (75, 180, 260, 260, 100)
        self.signal_tree = self.make_tree(parent, columns, headings, widths)

    def load_default_dbc(self):
        folder = self.project_root / "dbc"
        if folder.exists():
            self.load_dbc(folder)

    def load_dbc(self, folder: Path):
        try:
            self.decoder.load_folder(folder)
            text = self.decoder.summary()
            if self.decoder.load_errors:
                text += f" / {len(self.decoder.load_errors)} errors"
            self.dbc_var.set(text)
            self.config["dbc_folder"] = str(folder)
        except Exception as exc:
            messagebox.showerror("DBC 載入失敗", str(exc))

    def choose_dbc_folder(self):
        folder = filedialog.askdirectory(initialdir=self.config.get("dbc_folder", str(self.project_root / "dbc")))
        if folder:
            self.load_dbc(Path(folder))

    def start_source(self, source: SourceBase):
        self.stop_source()
        self.source = source
        self.state.source_name = source.name
        self.state.source_status = "啟動中"
        self.source_var.set(source.name)
        source.start()

    def open_replay(self):
        path = filedialog.askopenfilename(
            title="選擇 EyeCAN/CAN 文字檔",
            initialdir=self.config.get("last_log_dir", str(self.project_root / "samples")),
            filetypes=[("CAN log", "*.log *.txt *.asc *.csv"), ("All files", "*.*")],
        )
        if not path:
            return
        self.config["last_log_dir"] = str(Path(path).parent)
        speed = self.speed_value()
        self.start_source(
            ReplaySource(self.events, path, speed=speed, loop=self.loop_replay_var.get())
        )

    def open_tail(self):
        path = filedialog.askopenfilename(
            title="選擇 EyeCAN 正在持續寫入的文字檔",
            initialdir=self.config.get("last_log_dir", str(self.project_root)),
            filetypes=[("CAN log", "*.log *.txt *.asc"), ("All files", "*.*")],
        )
        if not path:
            return
        from_start = messagebox.askyesno("Tail Log", "要從檔案開頭開始讀取嗎？\n選「否」會從目前檔案結尾開始追蹤。")
        self.start_source(TailFileSource(self.events, path, from_start=from_start))

    def connect_python_can(self):
        dialog = tk.Toplevel(self.root)
        dialog.title("Python-CAN / EyeCAN 連線")
        dialog.transient(self.root)
        dialog.grab_set()
        fields = [
            ("Interface", self.interface_var, ["slcan", "pcan", "vector", "kvaser", "socketcan", "virtual"]),
            ("Channel / COM", self.channel_var, None),
            ("CAN bitrate", self.bitrate_var, ["250000", "500000", "1000000"]),
            ("Serial baud", self.serial_baud_var, ["115200", "460800", "921600", "2000000"]),
        ]
        for row, (label, variable, values) in enumerate(fields):
            ttk.Label(dialog, text=label).grid(row=row, column=0, sticky="e", padx=8, pady=6)
            if values:
                widget = ttk.Combobox(dialog, textvariable=variable, values=values, width=24)
            else:
                widget = ttk.Entry(dialog, textvariable=variable, width=27)
            widget.grid(row=row, column=1, padx=8, pady=6)

        record_var = tk.BooleanVar(value=False)
        ttk.Checkbutton(dialog, text="同時記錄為 EyeCAN 文字格式", variable=record_var).grid(row=4, column=0, columnspan=2, pady=5)

        def connect():
            record_path = ""
            if record_var.get():
                record_path = filedialog.asksaveasfilename(defaultextension=".log", filetypes=[("Log", "*.log")])
                if not record_path:
                    return
            config = {
                "interface": self.interface_var.get(), "channel": self.channel_var.get(),
                "bitrate": int(self.bitrate_var.get()), "serial_baud": int(self.serial_baud_var.get()),
                "record_path": record_path,
            }
            dialog.destroy()
            self.start_source(PythonCanSource(self.events, config))

        buttons = ttk.Frame(dialog)
        buttons.grid(row=5, column=0, columnspan=2, pady=10)
        ttk.Button(buttons, text="連線", command=connect).pack(side="left", padx=5)
        ttk.Button(buttons, text="取消", command=dialog.destroy).pack(side="left", padx=5)
        ttk.Label(dialog, text="程式不傳送 CAN；僅接收與記錄。", foreground="#555555").grid(row=6, column=0, columnspan=2, pady=(0, 8))

    def connect_serial_text(self):
        port = simpledialog.askstring("序列埠文字", "COM Port，例如 COM3：", initialvalue=self.channel_var.get())
        if not port:
            return
        baud = simpledialog.askinteger("序列埠文字", "Baudrate：", initialvalue=int(self.serial_baud_var.get()))
        if not baud:
            return
        self.start_source(SerialTextSource(self.events, port, baud))

    def stop_source(self):
        if self.source is not None:
            self.source.stop()
            self.source = None
        self.status_var.set("停止")
        self.state.source_status = "停止"

    def toggle_pause(self):
        if self.source is None:
            return
        if self.source.pause_event.is_set():
            self.source.pause()
            self.status_var.set("暫停")
        else:
            self.source.resume()
            self.status_var.set("執行中")

    def speed_value(self) -> float:
        text = self.replay_speed_var.get()
        if text == "Max":
            return math.inf
        try:
            return float(text.rstrip("x"))
        except ValueError:
            return 1.0

    def update_replay_speed(self):
        if isinstance(self.source, ReplaySource):
            self.source.set_speed(self.speed_value())

    def update_replay_loop(self):
        if isinstance(self.source, ReplaySource):
            self.source.set_loop(self.loop_replay_var.get())

    def clear_state(self):
        source_name = self.state.source_name
        source_status = self.state.source_status
        self.state.reset()
        self.state.source_name = source_name
        self.state.source_status = source_status
        self.last_raw_history_count = 0
        self.raw_text.delete("1.0", "end")

    def export_snapshot(self):
        default = self.project_root / "exports" / f"ME8_snapshot_{time.strftime('%Y%m%d_%H%M%S')}.json"
        path = filedialog.asksaveasfilename(
            title="匯出目前狀態",
            initialfile=default.name,
            initialdir=default.parent,
            defaultextension=".json",
            filetypes=[("JSON", "*.json")],
        )
        if path:
            try:
                self.state.save_snapshot(path)
                messagebox.showinfo("匯出完成", path)
            except Exception as exc:
                messagebox.showerror("匯出失敗", str(exc))

    def poll_events(self):
        processed = 0
        deadline = time.perf_counter() + 0.012
        try:
            while processed < 3000 and time.perf_counter() < deadline:
                event = self.events.get_nowait()
                processed += 1
                event_type = event.get("type")
                if event_type == "frame":
                    frame = event["frame"]
                    decoded = self.decoder.decode(frame)
                    self.state.apply(decoded)
                    self.frames_since_rate += 1
                elif event_type == "status":
                    self.status_var.set(event.get("text", ""))
                    self.state.source_status = event.get("text", "")
                    progress = event.get("progress")
                    if progress is not None:
                        self.progress_var.set(progress)
                elif event_type == "error":
                    self.status_var.set("錯誤")
                    messagebox.showerror("資料來源錯誤", event.get("text", "Unknown error"))
        except queue.Empty:
            pass
        # Large Max-speed logs can continuously fill the queue. Yield to Tk often
        # enough for repaint, window movement and user controls to stay responsive.
        self.root.after(1 if not self.events.empty() else 20, self.poll_events)

    def refresh_ui(self):
        now = time.monotonic()
        delta = now - self.last_rate_wall
        if delta >= 1.0:
            self.frame_rate = self.frames_since_rate / delta
            self.frames_since_rate = 0
            self.last_rate_wall = now
        self.rate_label.configure(text=f"{self.frame_rate:.1f} fps | {self.state.total_frames:,} frames")

        self.refresh_dashboard()
        self.refresh_objects(self.objects_tree)
        self.refresh_hazards()
        self.refresh_lanes()
        self.refresh_key_value_tree(self.warning_tree, self.state.warnings)
        self.refresh_key_value_tree(self.vehicle_tree, self.state.vehicle)
        self.refresh_key_value_tree(self.tsr_tree, self.state.tsr)
        self.refresh_key_value_tree(self.failsafe_tree, self.state.failsafes)
        self.refresh_key_value_tree(self.system_tree, self.state.system)
        self.refresh_headers()
        self.refresh_raw()
        self.refresh_signal_browser()
        self.road_canvas.redraw()
        self.lane_canvas.redraw()
        self.root.after(100, self.refresh_ui)

    def refresh_dashboard(self):
        speed = self.state.first(self.state.vehicle, "speed", default=None)
        self.cards["speed"].set(fmt(speed, 0, " km/h"))
        headway_valid = bool(self.state.first(self.state.warnings, "Headway_valid", default=0))
        headway_raw = self.state.first(self.state.warnings, "Headway_measurement", default=None)
        headway = float(headway_raw) / 10 if headway_raw is not None and headway_valid else None
        self.cards["headway"].set(fmt(headway, 1, " s"))

        sign = None
        for key in ("Vision_only_Sign_Type_D1", "Vision_only_Sign_Type_D2", "Vision_only_Sign_Type_D3", "Vision_only_Sign_Type_D4"):
            value = self.state.first(self.state.tsr, key, default=None)
            if value not in (None, 254, 255):
                sign = self.state.text(self.state.tsr, key, default=str(value))
                break
        self.cards["tsr"].set(sign or "-")
        objects = self.state.active_objects()
        hazards = self.state.active_hazards()
        self.cards["objects"].set(str(len(objects)))
        self.cards["hazards"].set(str(len(hazards)))
        cipv_id = self.state.first(self.state.object_header, "VD_CIPV_ID", default=None)
        self.cards["cipv"].set(fmt(cipv_id, 0))

        w = self.state.warnings
        self.indicators["fcw"].set(bool(self.state.first(w, "FCW_on", default=0)), warning=True)
        pcw = self.state.first(w, "PCW_PedDZ", default=0)
        self.indicators["pcw"].set(bool(pcw), warning=True, text=f"PCW / Ped DZ: {self.state.text(w, 'PCW_PedDZ', default=str(pcw))}")
        self.indicators["lldw"].set(bool(self.state.first(w, "LLDW_on", default=0)), warning=True)
        self.indicators["rldw"].set(bool(self.state.first(w, "RLDW_on", default=0)), warning=True)
        hw_level = self.state.first(w, "HW_Warning_level", default=0)
        self.indicators["hmw"].set(bool(hw_level), warning=hw_level == 2, text=f"HMW: {self.state.text(w, 'HW_Warning_level', default=str(hw_level))}")
        sli = self.state.first(w, "SLI_Alert", default=0)
        self.indicators["sli"].set(bool(sli), warning=True)
        failsafe = self.state.first(w, "Fail_safe", default=0)
        detailed_fs = any(
            isinstance(v, (int, float)) and v not in (0, 1)
            for key, v in self.state.failsafes.values.items() if key.startswith("FS_")
        )
        self.indicators["failsafe"].set(bool(failsafe or detailed_fs), warning=True)
        tamper = self.state.first(w, "TamperAlert", "ShowTamperAlert", default=0)
        self.indicators["tamper"].set(bool(tamper), warning=True)

        vehicle = self.state.vehicle
        for key, signal in {
            "brake": "Brakes", "left": "Left_blink", "right": "Right_blink",
            "wiper": "Wipers", "high": "HighBeam", "gyro": "Gyro_Data",
        }.items():
            self.vehicle_labels[key].configure(text=self.state.text(vehicle, signal, default="-"))

        lines = [
            f"資料來源：{self.state.source_name}",
            f"DBC：{self.decoder.summary()}",
            f"Decoded / Unknown：{self.state.decoded_frames:,} / {self.state.unknown_frames:,}",
        ]
        if objects:
            nearest = min(objects, key=lambda item: numeric(item[1], "Long_Distance", 9999))
            slot, entity = nearest
            lines.append(
                f"最近 Object：slot {slot}, ID {numeric(entity, 'Obj_ID', '-')}, "
                f"{CLASS_NAMES.get(numeric(entity, 'Object_Class', -1), display(entity, 'Object_Class'))}, "
                f"距離 {fmt(numeric(entity, 'Long_Distance', None))} m"
            )
            general = [item for item in objects if numeric(item[1], "Object_Class", -1) == 5]
            if general:
                lines.append(f"General Object：{len(general)} 個（不代表已確認為三角錐或紙箱）")
        else:
            lines.append("目前沒有有效 Objects。")
        if hazards:
            nearest_hzd = min(hazards, key=lambda item: numeric(item[1], "HZD_Longitudinal_Position", 9999))
            slot, entity = nearest_hzd
            lines.append(
                f"最近 Hazard：slot {slot}, 距離 {fmt(numeric(entity, 'HZD_Longitudinal_Position', None))} m, "
                f"存在機率 {fmt(numeric(entity, 'HZD_ExistenceProb', None), 3)}"
            )
        else:
            lines.append("目前沒有有效 Hazards。")
        self.summary_text.configure(state="normal")
        self.summary_text.delete("1.0", "end")
        self.summary_text.insert("1.0", "\n".join(lines))
        self.summary_text.configure(state="disabled")

    def object_rows(self):
        cipv_id = self.state.first(self.state.object_header, "VD_CIPV_ID", default=None)
        for slot, entity in self.state.active_objects():
            obj_id = numeric(entity, "Obj_ID", None)
            class_code = numeric(entity, "Object_Class", -1)
            lane_code = numeric(entity, "OBJ_Lane_Assignment", -1)
            tag = "cipv" if cipv_id is not None and obj_id == cipv_id else "general" if class_code == 5 else "ped" if class_code == 4 else ""
            yield (
                slot, fmt(obj_id, 0), "YES" if cipv_id is not None and obj_id == cipv_id else "",
                CLASS_NAMES.get(class_code, display(entity, "Object_Class")), LANE_NAMES.get(lane_code, display(entity, "OBJ_Lane_Assignment")),
                fmt(numeric(entity, "Long_Distance")), fmt(numeric(entity, "Lateral_Distance")),
                fmt(numeric(entity, "OBJ_Width")), fmt(numeric(entity, "OBJ_Length")),
                fmt(numeric(entity, "Absolute_Speed")), fmt(numeric(entity, "Relative_Long_Velocity")),
                fmt(numeric(entity, "Relative_Lat_Velocity")), fmt(numeric(entity, "Absolute_Long_Acc")),
                MOTION_NAMES.get(numeric(entity, "OBJ_Motion_Status", -1), display(entity, "OBJ_Motion_Status")),
                display(entity, "OBJ_Motion_Category"), display(entity, "Brake_Light"),
                display(entity, "Turn_Indicator_Left"), display(entity, "Turn_Indicator_Right"), tag,
            )

    def refresh_objects(self, tree):
        for item in tree.get_children():
            tree.delete(item)
        for row in self.object_rows():
            *values, tag = row
            tree.insert("", "end", values=values, tags=(tag,) if tag else ())

    def refresh_hazards(self):
        for item in self.hazards_tree.get_children():
            self.hazards_tree.delete(item)
        valid = self.state.text(self.state.hazard_header, "Valid_Frame")
        count = self.state.first(self.state.hazard_header, "Num_Hazards_Objects", default="-")
        timestamp = self.state.first(self.state.hazard_header, "imageTimestamp", default="-")
        self.hazard_header_label.configure(text=f"Hazards Header: Valid={valid}, Count={count}, ImageTimestamp={timestamp}")
        now = time.monotonic()
        for slot, entity in self.state.active_hazards():
            values = (
                slot, fmt(numeric(entity, "HZD_ID"), 0), fmt(numeric(entity, "HZD_ExistenceProb"), 3),
                fmt(numeric(entity, "HZD_Longitudinal_Position")), fmt(numeric(entity, "HZD_Lateral_Position")),
                fmt(numeric(entity, "HZD_Vertical_Position")), fmt(numeric(entity, "HZD_Width")),
                fmt(numeric(entity, "HZD_Height")), fmt(numeric(entity, "HZD_Lateral_STD")),
                fmt(numeric(entity, "HZD_Longitudinal_STD")), f"{now - entity.last_wall:.1f}s",
            )
            self.hazards_tree.insert("", "end", values=values, tags=("active",))

    def refresh_lanes(self):
        for item in self.lanes_tree.get_children():
            self.lanes_tree.delete(item)
        for side, entity in self.state.host_lanes.items():
            self.lanes_tree.insert("", "end", values=(
                "Host", side, display(entity, "LH_Lanemark_Type"), fmt(numeric(entity, "LH_Confidence"), 0),
                fmt(numeric(entity, "LH_VR_Start")), fmt(numeric(entity, "LH_VR_End")),
                fmt(numeric(entity, "LH_C0"), 4), fmt(numeric(entity, "LH_C1"), 6),
                fmt(numeric(entity, "LH_C2"), 8), fmt(numeric(entity, "LH_C3"), 10), "-",
            ))
        for slot, entity in self.state.adjacent_lanes.items():
            self.lanes_tree.insert("", "end", values=(
                "Adjacent", slot, display(entity, "Adjacent_Type"), fmt(numeric(entity, "Adjacent_Confidence"), 0),
                fmt(numeric(entity, "Adjacent_View_Range_Start")), fmt(numeric(entity, "Adjacent_View_Range_End")),
                fmt(numeric(entity, "Adjacent_Line_C0"), 4), fmt(numeric(entity, "Adjacent_Line_C1"), 6),
                fmt(numeric(entity, "Adjacent_Line_C2"), 8), fmt(numeric(entity, "Adjacent_Line_C3"), 10),
                display(entity, "Adjacent_Line_Role"),
            ))

    @staticmethod
    def refresh_key_value_tree(tree, entity: EntityState):
        for item in tree.get_children():
            tree.delete(item)
        for key in sorted(entity.values):
            tree.insert("", "end", values=(key, entity.display.get(key, str(entity.values[key]))))

    def refresh_headers(self):
        for item in self.header_tree.get_children():
            self.header_tree.delete(item)
        groups = [
            ("Objects Header", self.state.object_header), ("Hazards Header", self.state.hazard_header),
            ("Host Lane Header", self.state.host_header), ("Adjacent Lane Header", self.state.adjacent_header),
        ]
        for title, entity in groups:
            self.header_tree.insert("", "end", values=(f"[{title}]", ""))
            for key in sorted(entity.values):
                self.header_tree.insert("", "end", values=(key, entity.display.get(key, str(entity.values[key]))))

    def refresh_raw(self):
        selected = self.raw_tree.selection()
        selected_id = self.raw_tree.item(selected[0], "values")[0] if selected else None
        for item in self.raw_tree.get_children():
            self.raw_tree.delete(item)
        for can_id, raw in sorted(self.state.raw_latest.items()):
            iid = self.raw_tree.insert("", "end", values=(
                f"0x{can_id:03X}", raw.name, len(raw.data), " ".join(f"{b:02X}" for b in raw.data),
                raw.count, f"{raw.hz:.1f}", f"{raw.timestamp:.3f}",
            ))
            if selected_id == f"0x{can_id:03X}":
                self.raw_tree.selection_set(iid)

        history = list(self.state.raw_history)
        new_count = len(history)
        if new_count != self.last_raw_history_count:
            self.raw_text.delete("1.0", "end")
            for decoded in history[-500:]:
                frame = decoded.frame
                self.raw_text.insert(
                    "end",
                    f"{frame.timestamp:12.3f}  0x{frame.can_id:03X}  {frame.hex_data:<24}  {decoded.message_name}\n",
                )
            self.raw_text.see("end")
            self.last_raw_history_count = new_count

    def show_raw_details(self, _event=None):
        selected = self.raw_tree.selection()
        if not selected:
            return
        value = self.raw_tree.item(selected[0], "values")[0]
        try:
            can_id = int(str(value), 16)
        except ValueError:
            return
        raw = self.state.raw_latest.get(can_id)
        if not raw:
            return
        details = [f"0x{can_id:03X} {raw.name}", f"Data: {' '.join(f'{b:02X}' for b in raw.data)}", ""]
        details.extend(f"{key} = {value}" for key, value in raw.decoded.items())
        self.raw_text.delete("1.0", "end")
        self.raw_text.insert("1.0", "\n".join(details))

    def refresh_signal_browser(self):
        filter_text = self.signal_filter_var.get().strip().lower()
        for item in self.signal_tree.get_children():
            self.signal_tree.delete(item)
        rows = []
        for (can_id, signal), (value, display_value, timestamp) in self.state.signal_values.items():
            raw = self.state.raw_latest.get(can_id)
            message = raw.name if raw else "Unknown"
            haystack = f"{can_id:03x} {message} {signal} {display_value}".lower()
            if filter_text and filter_text not in haystack:
                continue
            rows.append((can_id, message, signal, display_value, timestamp))
        for can_id, message, signal, display_value, timestamp in sorted(rows, key=lambda x: (x[0], x[2])):
            self.signal_tree.insert("", "end", values=(f"0x{can_id:03X}", message, signal, display_value, f"{timestamp:.3f}"))

    def update_road_distance(self):
        value = max(20, float(self.road_distance_var.get()))
        self.road_canvas.max_distance = value
        self.lane_canvas.max_distance = value

    def open_road_window(self):
        win = tk.Toplevel(self.root)
        win.title("ME8 道路圖形視窗")
        win.geometry("900x800")
        canvas = RoadCanvas(win, self.state)
        canvas.pack(fill="both", expand=True)
        canvas.max_distance = self.road_canvas.max_distance

        def tick():
            if win.winfo_exists():
                canvas.redraw()
                win.after(100, tick)
        tick()

    def open_objects_window(self):
        win = tk.Toplevel(self.root)
        win.title("ME8 Objects 視窗")
        win.geometry("1400x500")
        columns = self.objects_tree["columns"]
        headings = [self.objects_tree.heading(col, "text") for col in columns]
        widths = [self.objects_tree.column(col, "width") for col in columns]
        tree = self.make_tree(win, columns, headings, widths)
        tree.tag_configure("general", background="#fff2a8")
        tree.tag_configure("ped", background="#ffcdd2")
        tree.tag_configure("cipv", background="#ffab91")

        def tick():
            if win.winfo_exists():
                self.refresh_objects(tree)
                win.after(150, tick)
        tick()

    def open_raw_window(self):
        win = tk.Toplevel(self.root)
        win.title("ME8 Raw CAN 視窗")
        win.geometry("1000x650")
        text = tk.Text(win, wrap="none", font=("Consolas", 10))
        text.pack(fill="both", expand=True)

        def tick():
            if not win.winfo_exists():
                return
            text.delete("1.0", "end")
            for decoded in list(self.state.raw_history)[-1000:]:
                frame = decoded.frame
                text.insert("end", f"{frame.timestamp:12.3f}  0x{frame.can_id:03X}  {frame.hex_data:<24}  {decoded.message_name}\n")
            text.see("end")
            win.after(250, tick)
        tick()

    def open_document_folder(self):
        configured = str(self.config.get("document_root", "")).strip()
        path = Path(configured) if configured else self.project_root
        try:
            if os.name == "nt":
                os.startfile(path)  # type: ignore[attr-defined]
            else:
                webbrowser.open(path.as_uri())
        except Exception as exc:
            messagebox.showerror("無法開啟", f"{path}\n{exc}")

    def on_close(self):
        self.stop_source()
        try:
            self.save_config()
        except Exception:
            pass
        self.root.destroy()
