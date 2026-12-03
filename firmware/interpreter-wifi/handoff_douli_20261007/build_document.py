"""Generate the vendor Word artifact and validate the JSON examples locally."""
from pathlib import Path
import json
from docx import Document
from docx.shared import Inches, Pt, RGBColor
from docx.enum.table import WD_TABLE_ALIGNMENT, WD_CELL_VERTICAL_ALIGNMENT
from docx.oxml import OxmlElement
from docx.oxml.ns import qn

ROOT = Path(__file__).parent

def font(style, size):
    style.font.name = 'Microsoft JhengHei'
    style.font.size = Pt(size)
    style.font.color.rgb = RGBColor(0, 0, 0)
    style.element.get_or_add_rPr().rFonts.set(qn('w:eastAsia'), 'Microsoft JhengHei')

def clean(text):
    return text.replace('`', '')

def table(doc, lines):
    rows = [[clean(v.strip()) for v in x.strip().strip('|').split('|')] for x in lines]
    rows = [rows[0]] + rows[2:]
    t = doc.add_table(rows=0, cols=len(rows[0]))
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = False
    widths = [2.15, 4.65] if len(rows[0]) == 2 else [2.15, 1.55, 3.10]
    # Event mapping needs room for its descriptions rather than its short metric.
    if rows[0][0] == 'code': widths = [2.20, 3.35, 1.25]
    for c, w in zip(t.columns, widths): c.width = Inches(w)
    pr = t._tbl.tblPr
    borders = OxmlElement('w:tblBorders')
    for side in ('top', 'left', 'bottom', 'right', 'insideH', 'insideV'):
        e = OxmlElement('w:'+side)
        for k,v in {'val':'single','sz':'4','color':'D9D9D9'}.items(): e.set(qn('w:'+k),v)
        borders.append(e)
    pr.append(borders)
    for n, values in enumerate(rows):
        row = t.add_row()
        if n == 0:
            e = OxmlElement('w:tblHeader'); row._tr.get_or_add_trPr().append(e)
        avoid = OxmlElement('w:cantSplit'); row._tr.get_or_add_trPr().append(avoid)
        for cell,value,w in zip(row.cells,values,widths):
            cell.width = Inches(w)
            cell.vertical_alignment = WD_CELL_VERTICAL_ALIGNMENT.CENTER
            tcpr = cell._tc.get_or_add_tcPr()
            shade = OxmlElement('w:shd'); shade.set(qn('w:fill'), 'DCE6F1' if n==0 else 'FFFFFF')
            tcpr.append(shade)
            margins = OxmlElement('w:tcMar')
            for side in ('top','bottom','left','right'):
                e=OxmlElement('w:'+side); e.set(qn('w:w'),'90');e.set(qn('w:type'),'dxa');margins.append(e)
            tcpr.append(margins)
            p=cell.paragraphs[0];p.paragraph_format.space_after=Pt(2);p.paragraph_format.space_before=Pt(2)
            p.paragraph_format.line_spacing=1.1
            r=p.add_run(value);r.font.size=Pt(10);r.bold=n==0
    doc.add_paragraph().paragraph_format.space_after=Pt(0)

def build():
    d=Document();s=d.sections[0]
    s.page_width=Inches(8.5);s.page_height=Inches(11)
    s.top_margin=s.bottom_margin=Inches(.7);s.left_margin=s.right_margin=Inches(.85)
    for name,size in [('Normal',11),('Title',21),('Heading 1',14),('Heading 2',12),('List Number',11)]: font(d.styles[name],size)
    d.styles['Normal'].paragraph_format.line_spacing=1.18
    d.styles['Normal'].paragraph_format.space_after=Pt(7)
    d.styles['Heading 1'].paragraph_format.space_before=Pt(13)
    d.styles['Heading 1'].paragraph_format.space_after=Pt(7)
    d.core_properties.title='Mobileye WiFi 轉譯器後台介接說明'
    d.core_properties.subject='斗立 API 對接與共同驗收'
    d.core_properties.author=''
    lines=(ROOT/'斗立介接說明.md').read_text(encoding='utf-8').splitlines()
    i=0
    while i<len(lines):
        line=lines[i]
        if not line.strip(): i+=1;continue
        if line.startswith('|'):
            block=[]
            while i<len(lines) and lines[i].startswith('|'):block.append(lines[i]);i+=1
            table(d,block);continue
        if line.startswith('# '):d.add_paragraph(clean(line[2:]),'Title')
        elif line.startswith('## '):d.add_paragraph(clean(line[3:]),'Heading 1')
        elif len(line)>2 and line[0].isdigit() and line[1:3]=='. ':d.add_paragraph(clean(line[3:]),'List Number')
        else:d.add_paragraph(clean(line))
        i+=1
    d.save(ROOT/'斗立介接說明.docx')
    for path in ROOT.glob('*.json'):
        j=json.loads(path.read_text(encoding='utf-8'))
        if 'schema_version' in j:
            assert j['schema_version']=='adas.v1'
            assert len(j['data'])<=16
            for r in j['data']:
                if r.get('measurement_type')=='count':
                    assert r['count']==1 and 'duration_sec' not in r and 'active_duration_sec' not in r
                if not r['time_valid']:
                    assert r['start_time_ms'] is None and r['last_seen_time_ms'] is None
                    assert r['time_source']=='server_received_time'
                if r['headway_valid'] is False:
                    assert r['headway_sec'] is None and r['estimated_distance_m'] is None
        print('JSON valid:',path.name)
    # Ensure all ten authored sections survive the Word conversion.
    assert len([p for p in d.paragraphs if p.style.name=='Heading 1'])==10
    print('DOCX created:',ROOT/'斗立介接說明.docx')

if __name__=='__main__':build()
