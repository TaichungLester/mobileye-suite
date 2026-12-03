from pathlib import Path
import re
import json
import sys
from docx import Document
from docx.shared import Inches, Pt, RGBColor
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.enum.table import WD_TABLE_ALIGNMENT, WD_CELL_VERTICAL_ALIGNMENT

root = Path(__file__).resolve().parents[1]
source = root / (sys.argv[1] if len(sys.argv)>1 else '斗立_JSON與警報格式_0.5.1.md')
output = source.with_suffix('.docx')
doc = Document()
sec = doc.sections[0]
sec.page_width, sec.page_height = Inches(8.5), Inches(11)
sec.top_margin = sec.bottom_margin = Inches(.7)
sec.left_margin = sec.right_margin = Inches(.7)
for name in ('Normal', 'Title', 'Heading 1', 'Heading 2'):
    style = doc.styles[name]
    style.font.name = 'Microsoft JhengHei'
    style.font.color.rgb = RGBColor(0, 0, 0)
    style.element.get_or_add_rPr().get_or_add_rFonts().set(qn('w:eastAsia'), 'Microsoft JhengHei')
    for border in list(style.element.xpath('.//w:pBdr')):
        border.getparent().remove(border)
doc.styles['Normal'].font.size = Pt(10.5)
doc.styles['Normal'].paragraph_format.space_after = Pt(6)
doc.styles['Normal'].paragraph_format.line_spacing = 1.10
doc.styles['Title'].font.size = Pt(23)
doc.styles['Heading 1'].font.size = Pt(15)

def clean(text):
    return re.sub(r'[`*]', '', text)

def para(text, style=None):
    p = doc.add_paragraph(style=style)
    for i, part in enumerate(re.split(r'(\*\*.*?\*\*|`[^`]+`)', text)):
        run = p.add_run(clean(part))
        if part.startswith('**'):
            run.bold = True
        if part.startswith('`'):
            run.font.name = 'Consolas'
    return p

def table(lines):
    rows = [[clean(v.strip()) for v in line.strip().strip('|').split('|')] for line in lines]
    rows = [r for r in rows if not all(re.fullmatch(r'[-: ]+', v) for v in r)]
    t = doc.add_table(rows=0, cols=len(rows[0]))
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = False
    if len(rows[0]) == 2:
        widths = [2.05, 5.05]
    elif len(rows[0]) == 3:
        widths = [1.65, 3.5, 1.95] if rows[0][0]=='code' else [1.55, 1.3, 4.25]
    else:
        widths = [2.0, 2.9, .9, 1.3]
    for c,w in zip(t.columns,widths): c.width = Inches(w)
    for i,row in enumerate(rows):
        cells = t.add_row().cells
        for cell,value,w in zip(cells,row,widths):
            cell.width = Inches(w)
            cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER
            p = cell.paragraphs[0]
            p.paragraph_format.space_after = Pt(4)
            p.paragraph_format.space_before = Pt(4)
            p.paragraph_format.line_spacing = 1.08
            grid = OxmlElement('w:snapToGrid');grid.set(qn('w:val'),'0')
            p._p.get_or_add_pPr().append(grid)
            r = p.add_run(value);r.font.size = Pt(10)
            if i == 0: r.bold = True
            props = cell._tc.get_or_add_tcPr()
            borders = OxmlElement('w:tcBorders')
            for side in ('top','left','bottom','right'):
                el = OxmlElement('w:'+side)
                for k,v in [('val','single'),('sz','4'),('color','D9D9D9')]: el.set(qn('w:'+k),v)
                borders.append(el)
            props.append(borders)
            margins = OxmlElement('w:tcMar')
            for side in ('top','left','bottom','right'):
                el = OxmlElement('w:'+side);el.set(qn('w:w'),'90');el.set(qn('w:type'),'dxa');margins.append(el)
            props.append(margins)
            if i == 0:
                shade=OxmlElement('w:shd');shade.set(qn('w:fill'),'E8EEF3');props.append(shade)
        no_split = OxmlElement('w:cantSplit');t.rows[-1]._tr.get_or_add_trPr().append(no_split)
        if i == 0:
            repeat=OxmlElement('w:tblHeader');t.rows[-1]._tr.get_or_add_trPr().append(repeat)
    doc.add_paragraph().paragraph_format.space_after = Pt(0)

lines=source.read_text(encoding='utf-8').splitlines()
i=0
while i < len(lines):
    line=lines[i]
    if line.startswith('```json'):
        code=[];i+=1
        while i<len(lines) and not lines[i].startswith('```'):
            code.append(lines[i]);i+=1
        json.loads('\n'.join(code))
        for code_index,item in enumerate(code):
            p=doc.add_paragraph()
            p.paragraph_format.space_after=Pt(0)
            p.paragraph_format.line_spacing=1
            p.paragraph_format.keep_with_next=code_index<len(code)-1
            r=p.add_run(item);r.font.name='Consolas';r.font.size=Pt(9.5)
    elif line.startswith('|'):
        group=[]
        while i<len(lines) and lines[i].startswith('|'):
            group.append(lines[i]);i+=1
        table(group);continue
    elif line.startswith('# '):
        doc.add_paragraph('ADAS JSON 與警報格式說明', style='Title')
    elif line.startswith('### '):
        doc.add_paragraph(clean(line[4:]),style='Heading 2')
    elif line.startswith('## '):
        text=clean(line[3:]).replace('. ', ' ').replace('：',' ').replace('、',' ')
        p=doc.add_paragraph(text,style='Heading 1')
        if text.startswith(('三 ','四 ','五 ','八 ')): p.paragraph_format.page_break_before=True
    elif line.startswith('- '):
        para(line[2:], 'List Bullet')
    elif line.strip():
        para(line)
    i+=1
doc.core_properties.title='ADAS JSON 與警報格式說明'
doc.core_properties.subject='斗立與CSBus接收端 JSON 及警報規則'
doc.core_properties.author=''
doc.save(output)
check=Document(output)
text='\n'.join(p.text for p in check.paragraphs)
assert 'https://www.matificial.com/Api_Adas_ScheTime.aspx' in text
assert 'https://www.csbus.com.tw/Api_Adas_ScheTime.aspx' in text
assert len(check.tables)>=2
print(output)
