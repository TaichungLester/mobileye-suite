"""Generate a KiCad 10 compatible carrier-board placement starter.

All module footprints are deliberately marked MEASURE / HOLD.  The board is
electrically net-assigned but unrouted so physical samples can be measured first.
"""
from uuid import uuid4


def u(): return str(uuid4())


nets = ["GND", "VIN_RAW", "+24V", "+5V", "+3V3", "CAN_TX", "CAN_RX", "CANH", "CANL", "RS485_TX", "RS485_A", "RS485_B", "LED_ST"]
net_id = {n: i + 1 for i, n in enumerate(nets)}


def pad(num, x, y, net, drill=1.2, size=2.2, shape="circle"):
    return f'''    (pad "{num}" thru_hole {shape} (at {x} {y}) (size {size} {size}) (drill {drill}) (layers "*.Cu" "*.Mask") (net {net_id[net]} "{net}"))\n'''


def fp(ref, value, x, y, pads, w, h, note="MEASURE BEFORE FAB"):
    body = f'''  (footprint "AVAS:{ref}_{value}" (layer "F.Cu") (at {x} {y})
    (property "Reference" "{ref}" (at 0 {-h/2-2} 0) (layer "F.SilkS"))
    (property "Value" "{value}" (at 0 {h/2+2} 0) (layer "F.Fab"))
    (fp_rect (start {-w/2} {-h/2}) (end {w/2} {h/2}) (stroke (width 0.3) (type default)) (fill none) (layer "F.SilkS"))
    (fp_text user "{note}" (at 0 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.18))))
'''
    for p in pads: body += pad(*p)
    return body + "  )\n"


out = f'''(kicad_pcb (version 20250513) (generator pcbnew)
  (general (thickness 1.6))
  (paper "A4")
  (layers (0 "F.Cu" signal) (31 "B.Cu" signal) (36 "B.SilkS" user "b.silkscreen") (37 "F.SilkS" user "f.silkscreen") (44 "Edge.Cuts" user))
  (setup (pad_to_mask_clearance 0))
'''
for n, i in net_id.items(): out += f'  (net {i} "{n}")\n'

# 100 x 80 mm nominal HOLD outline
out += '''  (gr_rect (start 20 20) (end 120 100) (stroke (width 0.5) (type default)) (fill none) (layer "Edge.Cuts"))
  (gr_text "AVAS V3 CARRIER — DIMENSION HOLD / NOT FOR FAB" (at 70 23) (layer "F.SilkS") (effects (font (size 1.4 1.4) (thickness 0.25))))
  (gr_text "F1 3A EXTERNAL" (at 31 31) (layer "F.SilkS") (effects (font (size 1 1))))
  (gr_text "GPIO17 -> BLUE RS485 TXD DIRECT" (at 77 96) (layer "F.SilkS") (effects (font (size 1.1 1.1) (thickness 0.2))))
'''

out += fp("J1", "24V_IN", 27, 40, [("1",-2.54,0,"VIN_RAW"),("2",2.54,0,"GND")], 10, 9, "24V+  GND")
out += fp("D1", "SR560", 39, 40, [("1",-7.62,0,"VIN_RAW"),("2",7.62,0,"+24V")], 19, 5, "A ->| K BAND")
out += fp("U2", "XL1509_MODULE", 48, 69, [("1",-7.62,-5.08,"+24V"),("2",-7.62,5.08,"GND"),("3",7.62,-5.08,"+5V"),("4",7.62,5.08,"GND")], 22, 17)
out += fp("U1", "ESP32_S3_DEVKIT_44P", 76, 59, [("1",-11.43,-20,"+5V"),("2",11.43,-20,"+3V3"),("3",-11.43,-15,"GND"),("4",11.43,-15,"CAN_RX"),("5",-11.43,-10,"CAN_TX"),("6",11.43,-10,"RS485_TX"),("7",-11.43,-5,"LED_ST")], 28, 52)
out += fp("U3", "VP230_MODULE", 104, 39, [("1",-6.35,0,"+3V3"),("2",-3.81,0,"GND"),("3",-1.27,0,"CAN_TX"),("4",1.27,0,"CAN_RX"),("5",3.81,0,"CANH"),("6",6.35,0,"CANL")], 18, 8)
out += fp("U4", "BLUE_RS485_MODULE", 103, 72, [("1",-7.62,-4,"+5V"),("2",-2.54,-4,"RS485_TX"),("4",2.54,-4,"GND"),("5",-2.54,4,"RS485_A"),("6",2.54,4,"RS485_B")], 20, 14)
out += fp("J2", "CAN_IN", 113, 49, [("1",0,-2.54,"CANH"),("2",0,0,"CANL"),("3",0,2.54,"GND")], 8, 11, "CANH CANL SHLD")
out += fp("J3", "SPEAKER", 113, 84, [("1",0,-3.81,"RS485_A"),("2",0,-1.27,"RS485_B"),("3",0,1.27,"GND"),("4",0,3.81,"+24V")], 8, 14, "A B GND 24V")
out += fp("J4", "MOBILEYE_5V", 27, 87, [("1",-2.54,0,"+5V"),("2",2.54,0,"GND")], 10, 8, "5V  GND")

for ref, x, y in [("H1",25,25),("H2",115,25),("H3",25,95),("H4",115,95)]:
    out += f'''  (footprint "MountingHole:MountingHole_3.2mm_M3" (layer "F.Cu") (at {x} {y})
    (property "Reference" "{ref}" (at 0 -4 0) (layer "F.SilkS"))
    (property "Value" "M3 HOLD" (at 0 4 0) (layer "F.Fab") hide)
    (fp_circle (center 0 0) (end 3 0) (stroke (width 0.3) (type default)) (fill none) (layer "F.SilkS"))
    (pad "" np_thru_hole circle (at 0 0) (size 3.2 3.2) (drill 3.2) (layers "*.Cu" "*.Mask")))\n'''

out += ")\n"
open("AVAS_V3_CARRIER.kicad_pcb", "w", encoding="utf-8").write(out)

