from pathlib import Path

from docx import Document
from docx.enum.section import WD_SECTION
from docx.enum.table import WD_CELL_VERTICAL_ALIGNMENT, WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Inches, Pt, RGBColor


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Bluetooth接收終端機_管理者快速操作說明.docx"
SCREEN_DIR = ROOT / "docs" / "screenshots"

TEAL = "00695C"
TEAL_DARK = "004D40"
AMBER = "FFC107"
LIGHT_TEAL = "E0F2F1"
LIGHT_GRAY = "F2F4F7"
MID_GRAY = "6B7280"
RED = "B3261E"
GREEN = "2E7D32"
WHITE = "FFFFFF"
BLACK = "1F2937"
FONT = "Microsoft JhengHei"


def set_run(run, size=11, bold=False, color=BLACK, italic=False):
    run.font.name = FONT
    run._element.get_or_add_rPr().rFonts.set(qn("w:eastAsia"), FONT)
    run._element.get_or_add_rPr().rFonts.set(qn("w:ascii"), FONT)
    run._element.get_or_add_rPr().rFonts.set(qn("w:hAnsi"), FONT)
    run.font.size = Pt(size)
    run.bold = bold
    run.italic = italic
    run.font.color.rgb = RGBColor.from_string(color)


def shade(cell, fill):
    tc_pr = cell._tc.get_or_add_tcPr()
    shd = tc_pr.find(qn("w:shd"))
    if shd is None:
        shd = OxmlElement("w:shd")
        tc_pr.append(shd)
    shd.set(qn("w:fill"), fill)


def set_cell_margins(cell, top=80, start=120, bottom=80, end=120):
    tc = cell._tc
    tc_pr = tc.get_or_add_tcPr()
    tc_mar = tc_pr.first_child_found_in("w:tcMar")
    if tc_mar is None:
        tc_mar = OxmlElement("w:tcMar")
        tc_pr.append(tc_mar)
    for margin, value in (("top", top), ("start", start), ("bottom", bottom), ("end", end)):
        node = tc_mar.find(qn(f"w:{margin}"))
        if node is None:
            node = OxmlElement(f"w:{margin}")
            tc_mar.append(node)
        node.set(qn("w:w"), str(value))
        node.set(qn("w:type"), "dxa")


def set_table_geometry(table, widths_dxa):
    table.autofit = False
    table.alignment = WD_TABLE_ALIGNMENT.LEFT
    tbl_pr = table._tbl.tblPr
    tbl_w = tbl_pr.find(qn("w:tblW"))
    if tbl_w is None:
        tbl_w = OxmlElement("w:tblW")
        tbl_pr.append(tbl_w)
    tbl_w.set(qn("w:w"), str(sum(widths_dxa)))
    tbl_w.set(qn("w:type"), "dxa")
    tbl_ind = tbl_pr.find(qn("w:tblInd"))
    if tbl_ind is None:
        tbl_ind = OxmlElement("w:tblInd")
        tbl_pr.append(tbl_ind)
    tbl_ind.set(qn("w:w"), "120")
    tbl_ind.set(qn("w:type"), "dxa")
    grid = table._tbl.tblGrid
    for child in list(grid):
        grid.remove(child)
    for width in widths_dxa:
        col = OxmlElement("w:gridCol")
        col.set(qn("w:w"), str(width))
        grid.append(col)
    for row in table.rows:
        for idx, cell in enumerate(row.cells):
            tc_pr = cell._tc.get_or_add_tcPr()
            tc_w = tc_pr.find(qn("w:tcW"))
            if tc_w is None:
                tc_w = OxmlElement("w:tcW")
                tc_pr.append(tc_w)
            tc_w.set(qn("w:w"), str(widths_dxa[idx]))
            tc_w.set(qn("w:type"), "dxa")
            set_cell_margins(cell)


def set_cell_text(cell, text, bold=False, color=BLACK, size=10.5, align=WD_ALIGN_PARAGRAPH.LEFT):
    cell.text = ""
    p = cell.paragraphs[0]
    p.alignment = align
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(0)
    r = p.add_run(text)
    set_run(r, size=size, bold=bold, color=color)
    cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER


def add_table(doc, headers, rows, widths_dxa):
    table = doc.add_table(rows=1, cols=len(headers))
    table.style = "Table Grid"
    set_table_geometry(table, widths_dxa)
    for idx, header in enumerate(headers):
        shade(table.rows[0].cells[idx], TEAL)
        set_cell_text(table.rows[0].cells[idx], header, bold=True, color=WHITE, size=10)
    tr_pr = table.rows[0]._tr.get_or_add_trPr()
    repeat = OxmlElement("w:tblHeader")
    repeat.set(qn("w:val"), "true")
    tr_pr.append(repeat)
    for row_data in rows:
        row = table.add_row()
        for idx, value in enumerate(row_data):
            set_cell_text(row.cells[idx], str(value), size=10)
        if len(table.rows) % 2 == 1:
            for cell in row.cells:
                shade(cell, LIGHT_GRAY)
    set_table_geometry(table, widths_dxa)
    doc.add_paragraph().paragraph_format.space_after = Pt(0)
    return table


def add_heading(doc, text, level=1):
    p = doc.add_paragraph(style=f"Heading {level}")
    p.paragraph_format.keep_with_next = True
    r = p.add_run(text)
    set_run(r, size={1: 16, 2: 13, 3: 12}[level], bold=True,
            color=TEAL_DARK if level == 1 else TEAL)
    return p


def add_body(doc, text, bold_prefix=None):
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(6)
    p.paragraph_format.line_spacing = 1.25
    if bold_prefix and text.startswith(bold_prefix):
        a = p.add_run(bold_prefix)
        set_run(a, bold=True, color=TEAL_DARK)
        b = p.add_run(text[len(bold_prefix):])
        set_run(b)
    else:
        set_run(p.add_run(text))
    return p


def add_step(doc, number, title, detail):
    p = doc.add_paragraph()
    p.paragraph_format.left_indent = Inches(0.05)
    p.paragraph_format.first_line_indent = Inches(-0.05)
    p.paragraph_format.space_after = Pt(5)
    p.paragraph_format.line_spacing = 1.2
    badge = p.add_run(f"{number}. ")
    set_run(badge, size=11, bold=True, color=TEAL)
    set_run(p.add_run(title), size=11, bold=True, color=BLACK)
    set_run(p.add_run(f"：{detail}"), size=11, color=BLACK)


def add_callout(doc, title, text, kind="info"):
    table = doc.add_table(rows=1, cols=1)
    table.style = "Table Grid"
    set_table_geometry(table, [9360])
    cell = table.cell(0, 0)
    shade(cell, LIGHT_TEAL if kind == "info" else "FFF4CE")
    p = cell.paragraphs[0]
    p.paragraph_format.space_after = Pt(2)
    set_run(p.add_run(title + " "), size=10.5, bold=True, color=TEAL_DARK)
    set_run(p.add_run(text), size=10.5, color=BLACK)
    doc.add_paragraph().paragraph_format.space_after = Pt(0)


def add_screenshot(doc, filename, caption):
    path = SCREEN_DIR / filename
    if not path.exists():
        return
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(6)
    p.paragraph_format.space_after = Pt(3)
    p.add_run().add_picture(str(path), width=Inches(2.55))
    cap = doc.add_paragraph()
    cap.alignment = WD_ALIGN_PARAGRAPH.CENTER
    cap.paragraph_format.space_after = Pt(8)
    set_run(cap.add_run(caption), size=9, italic=True, color=MID_GRAY)


def add_page_number(paragraph):
    paragraph.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    set_run(paragraph.add_run("Bluetooth 接收終端機｜第 "), size=9, color=MID_GRAY)
    run = paragraph.add_run()
    fld_char1 = OxmlElement("w:fldChar")
    fld_char1.set(qn("w:fldCharType"), "begin")
    instr = OxmlElement("w:instrText")
    instr.set(qn("xml:space"), "preserve")
    instr.text = "PAGE"
    fld_char2 = OxmlElement("w:fldChar")
    fld_char2.set(qn("w:fldCharType"), "end")
    run._r.append(fld_char1)
    run._r.append(instr)
    run._r.append(fld_char2)
    set_run(run, size=9, color=MID_GRAY)
    set_run(paragraph.add_run(" 頁"), size=9, color=MID_GRAY)


def setup_styles(doc):
    styles = doc.styles
    normal = styles["Normal"]
    normal.font.name = FONT
    normal._element.rPr.rFonts.set(qn("w:eastAsia"), FONT)
    normal.font.size = Pt(11)
    normal.paragraph_format.space_after = Pt(6)
    normal.paragraph_format.line_spacing = 1.25
    for level, size, before, after in ((1, 16, 18, 10), (2, 13, 14, 7), (3, 12, 10, 5)):
        style = styles[f"Heading {level}"]
        style.font.name = FONT
        style._element.rPr.rFonts.set(qn("w:eastAsia"), FONT)
        style.font.size = Pt(size)
        style.font.bold = True
        style.font.color.rgb = RGBColor.from_string(TEAL_DARK if level == 1 else TEAL)
        style.paragraph_format.space_before = Pt(before)
        style.paragraph_format.space_after = Pt(after)
        style.paragraph_format.keep_with_next = True


def build():
    doc = Document()
    section = doc.sections[0]
    section.page_width = Inches(8.5)
    section.page_height = Inches(11)
    section.top_margin = Inches(0.75)
    section.bottom_margin = Inches(0.7)
    section.left_margin = Inches(0.8)
    section.right_margin = Inches(0.8)
    section.header_distance = Inches(0.35)
    section.footer_distance = Inches(0.35)
    setup_styles(doc)

    header = section.header.paragraphs[0]
    header.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    set_run(header.add_run("管理者快速操作手冊"), size=9, bold=True, color=TEAL)
    add_page_number(section.footer.paragraphs[0])

    # Compact operational masthead.
    kicker = doc.add_paragraph()
    kicker.paragraph_format.space_after = Pt(2)
    set_run(kicker.add_run("SOFTWARE QUICK GUIDE"), size=9.5, bold=True, color=TEAL)
    title = doc.add_paragraph()
    title.paragraph_format.space_after = Pt(4)
    set_run(title.add_run("Mobileye 藍牙接收終端機"), size=25, bold=True, color=TEAL_DARK)
    subtitle = doc.add_paragraph()
    subtitle.paragraph_format.space_after = Pt(14)
    set_run(subtitle.add_run("管理者快速操作說明｜安裝、連線、警示判讀與統計"), size=12.5, color=MID_GRAY)

    add_callout(doc, "5 分鐘快速上手", "安裝 APK → 開啟藍牙權限 → 掃描並配對裝置 → 點「連線」→ 查看警示狀態與統計。")

    add_heading(doc, "1. 軟體用途", 1)
    add_body(doc, "本 App 用於接收 ESP32-WROOM-32 或其他 Bluetooth Classic SPP 裝置傳送的資料，並顯示 Mobileye 警示狀態、攝影機 CAN 訊號接收情況與警示次數統計。App 只接收資料，不會傳送控制命令。")
    add_table(doc, ["功能", "管理者可看到的資訊"], [
        ("藍牙連線", "已配對/附近裝置、MAC 位址、配對狀態、RSSI 訊號強度、連線狀態"),
        ("接收資料", "ASCII 或 HEX 即時資料，可清除並自動捲動"),
        ("警示狀態", "FCW、LDW、車距、行人 DZ/PCW、車速、方向燈及診斷旗標"),
        ("CAN 接收", "0x610 左後、0x620 右後、0x630 前側是否持續收到訊號"),
        ("警示統計", "各類警示事件次數、DZ/PCW 分開統計、可調事件合併規則"),
    ], [2200, 7160])

    add_heading(doc, "2. 安裝與首次啟動", 1)
    add_step(doc, 1, "取得 APK", "從 LINE、Email 或雲端硬碟下載 app-debug.apk。若 LINE 收到的是 ZIP，請先解壓縮，再點 APK。")
    add_step(doc, 2, "允許安裝", "第一次安裝時，依系統提示允許目前的檔案管理 App 或 LINE「安裝未知應用程式」。")
    add_step(doc, 3, "開啟權限", "首次啟動時允許「附近裝置」權限；Android 12 以上會要求藍牙掃描與連線權限。")
    add_step(doc, 4, "開啟藍牙", "若藍牙尚未開啟，按畫面上的「開啟藍牙」並接受系統提示。")
    add_callout(doc, "注意", "若手機已安裝不同簽章版本而無法覆蓋安裝，請先移除舊版再安裝。移除 App 會清除 App 內的暫存統計。", kind="warning")

    add_heading(doc, "3. 藍牙掃描、配對與連線", 1)
    add_step(doc, 1, "準備裝置", "確認 ESP32/ADAS 裝置已通電，並處於可被搜尋的 Bluetooth Classic SPP 模式。")
    add_step(doc, 2, "掃描裝置", "在「藍牙連線」分頁按右上方「掃描裝置」，等待約 5–15 秒。")
    add_step(doc, 3, "配對", "在「附近未配對裝置」找到裝置名稱或 MAC 位址，按「配對」，依系統提示完成。")
    add_step(doc, 4, "連線", "配對成功後，裝置移至「已配對裝置」。按裝置右側「連線」。成功後按鈕會變成「取消連線」。")
    add_step(doc, 5, "解除配對", "如需重新配對，按「取消配對」。裝置會移回附近裝置或需重新掃描。")
    add_table(doc, ["RSSI (dBm)", "大致判讀"], [
        ("-30 ～ -55", "很強，裝置距離近"),
        ("-56 ～ -70", "良好，通常可穩定使用"),
        ("-71 ～ -85", "偏弱，可能受距離或遮蔽物影響"),
        ("低於 -85", "很弱，建議縮短距離或檢查天線/供電"),
        ("— dBm", "尚未掃描到 RSSI；重新按「掃描裝置」即可更新"),
    ], [2200, 7160])
    add_screenshot(doc, "01_bluetooth.png", "圖 1｜藍牙連線：掃描、RSSI、連線與取消配對按鈕")

    doc.add_page_break()
    add_heading(doc, "4. 警示狀態快速判讀", 1)
    add_body(doc, "切換到「警示狀態」分頁。圖示亮起代表目前收到對應警示；灰暗代表未觸發。行人警示以等級區分：DZ 是進入危險區，PCW 是碰撞警示。")
    add_table(doc, ["項目", "說明"], [
        ("FCW", "前方碰撞警示"),
        ("LDW 左 / 右", "車道偏移警示"),
        ("車距", "紅色代表距離過近；數字為秒數"),
        ("行人（前/前側/左後/右後）", "DZ 與 PCW 依訊號等級顯示"),
        ("車速 / 方向燈", "由 CAN 0x760 更新"),
        ("Error / Tamper / Failsafe / Maintenance", "顯示系統診斷狀態"),
    ], [2900, 6460])
    add_screenshot(doc, "02_warning.png", "圖 2｜警示狀態：警示圖示、攝影機 CAN 接收狀態與原始資料")

    add_heading(doc, "5. 0x610 / 0x620 / 0x630 接收狀態", 1)
    add_body(doc, "「攝影機 CAN 訊號接收狀態」會獨立顯示三個攝影機訊號。只要最近持續收到對應訊框就顯示綠色「已接收」；超過約 1.5 秒未收到則顯示灰色「未接收」。")
    add_table(doc, ["CAN ID", "位置", "管理判讀"], [
        ("0x610", "左後攝影機", "應持續顯示已接收；未接收時檢查攝影機、CAN 與轉接器"),
        ("0x620", "右後攝影機", "應持續顯示已接收；未接收時檢查攝影機、CAN 與轉接器"),
        ("0x630", "前側攝影機", "應持續顯示已接收；未接收時檢查攝影機、CAN 與轉接器"),
    ], [1600, 2200, 5560])
    add_callout(doc, "判斷原則", "「未接收」表示最近沒有完整收到該 CAN 訊框，不等於一定有警示；「已接收」也不代表目前一定有 DZ 或 PCW。")

    add_heading(doc, "6. 警示統計", 1)
    add_body(doc, "切換到「警示統計」分頁，可查看各類警示事件次數。行人的 DZ 與 PCW、前/前側/左後/右後均分開計算。")
    add_table(doc, ["設定", "預設值", "作用"], [
        ("合併間隔", "0.5 秒", "同一警示短暫中斷後，在此時間內再次出現仍算同一次"),
        ("連續上限", "5 秒", "警示一直保持時，每達此時間視為新的統計事件"),
        ("重設統計", "—", "將目前所有警示次數歸零，不影響藍牙連線"),
    ], [2100, 1500, 5760])
    add_step(doc, 1, "調整規則", "在統計頁輸入秒數，按「套用」。")
    add_step(doc, 2, "開始量測", "建議正式測試前先按「重設統計」。")
    add_step(doc, 3, "結束記錄", "測試結束後先截圖或人工抄錄，再關閉 App 或重設。")
    add_callout(doc, "範例", "同一警示在 0.3 秒內消失又出現，合併間隔設為 0.5 秒時仍算一次；若警示連續維持 12 秒且連續上限為 5 秒，會依區段累計。")
    add_screenshot(doc, "03_stats.png", "圖 3｜警示統計：可調合併間隔、連續上限與各警示計數")

    add_heading(doc, "7. ASCII / HEX 接收資料", 1)
    add_body(doc, "警示狀態頁下方的「接收資料」可切換 ASCII 與 HEX。")
    add_table(doc, ["模式", "適用情況"], [
        ("ASCII", "查看 UTF-8 文字、中文訊息、除錯文字與可讀輸出"),
        ("HEX", "查看原始封包、CAN/二進位資料、確認每個位元組是否正確"),
        ("清除", "只清除畫面中的接收紀錄，不會中斷藍牙連線"),
    ], [1800, 7560])

    add_heading(doc, "8. 常見問題排除", 1)
    add_table(doc, ["問題", "處理方式"], [
        ("掃描不到 ESP32", "確認裝置是 Bluetooth Classic SPP，不是只有 BLE；重新通電、靠近手機、再掃描。"),
        ("系統設定找得到，App 找不到", "確認已允許附近裝置權限；關閉其他正在掃描藍牙的 App，再重新掃描。"),
        ("已配對但無法連線", "確認裝置沒有被另一支手機/電腦占用；取消配對後重新配對。"),
        ("RSSI 顯示 —", "RSSI 只會在掃描時取得；按「掃描裝置」更新。"),
        ("0x610/620/630 未接收", "檢查對應攝影機供電、CAN 線路、ADAS Interpreter 與 ESP32 SPP 輸出。"),
        ("警示次數太多/太少", "調整合併間隔與連續上限；測試前重設統計。"),
        ("中文字亂碼", "確認發送端使用 UTF-8；或改用 HEX 查看原始資料。"),
        ("突然中斷", "檢查 ESP32 供電、距離、天線與是否被其他裝置搶占連線。"),
    ], [2900, 6460])

    add_heading(doc, "9. 管理者每日檢查清單", 1)
    for item in [
        "手機藍牙已開啟，App 權限正常。",
        "正確裝置名稱/MAC 位址已配對並顯示已連線。",
        "RSSI 建議高於 -85 dBm，且資料持續更新。",
        "0x610、0x620、0x630 皆顯示已接收。",
        "正式量測前已重設統計，合併間隔與連續上限符合測試規則。",
        "測試結束後已截圖或記錄統計結果。",
    ]:
        p = doc.add_paragraph()
        p.paragraph_format.left_indent = Inches(0.2)
        p.paragraph_format.first_line_indent = Inches(-0.2)
        p.paragraph_format.space_after = Pt(4)
        set_run(p.add_run("☐ "), size=12, bold=True, color=TEAL)
        set_run(p.add_run(item), size=11)

    add_callout(doc, "版本備註", "本說明依目前測試版編寫；App 介面或統計規則更新後請同步修訂。", kind="warning")

    doc.core_properties.title = "Mobileye 藍牙接收終端機－管理者快速操作說明"
    doc.core_properties.subject = "安裝、藍牙連線、警示判讀與統計操作"
    doc.core_properties.author = ""
    doc.core_properties.keywords = "Mobileye, Bluetooth, SPP, 管理者, 操作說明"
    doc.save(OUT)
    print(OUT)


if __name__ == "__main__":
    build()
