# Breadboard wiring diagram: CC2500 module (951-2500-1B, pin-scan wiring) + ESP32 DevKit 30 pin
import re
import sys

OUT = sys.argv[1]
P = 22                       # row pitch
R0, R1 = 12, 31              # rows shown
Y0 = 150                     # y of row R0
def ry(r): return Y0 + (r - R0) * P

# columns (x)
LB = {c: x for c, x in zip("abcde", [78, 100, 122, 144, 166])}
LB.update({c: x for c, x in zip("fghij", [214, 236, 258, 280, 302])})
RB = {c: x for c, x in zip("abcde", [386, 408, 430, 452, 474])}
RB.update({c: x for c, x in zip("fghij", [522, 544, 566, 588, 610])})

LEFT_PINS = ["EN", "VP", "VN", "D34", "D35", "D32", "D33", "D25", "D26", "D27", "D14", "D12", "D13", "GND", "VIN"]
RIGHT_PINS = ["D23", "D22", "TX0", "RX0", "D21", "D19", "D18", "D5", "TX2", "RX2", "D4", "D2", "D15", "GND", "3V3"]
LEFT_X, RIGHT_X = LB["j"], RB["d"]   # ESP32 pin columns: left board j, right board c

o = []
step = ""                    # step key of what is being drawn; "" = always shown (page's data-steps uses the same keys)
def a(s): o.append(re.sub(r"<(\w+)", rf'<\1 data-s="{step}"', s) if step else s)
a('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 980" width="1000" height="980" '
  'font-family="\'Segoe UI\',\'Noto Sans TC\',\'Microsoft JhengHei\',sans-serif">')
a('<rect width="100%" height="100%" fill="#f8fafc"/>')
a('<text x="24" y="36" font-size="20" font-weight="700" fill="#0f172a">ESP32 遙控器第 1 階段：CC2500 模組麵包板接線（掃描接線，2026-12-18）</text>')
a('<text x="24" y="60" font-size="13" fill="#475569">兩塊 400 孔麵包板並排，ESP32 跨在中間；同一排 a～e 五孔相通、f～j 五孔相通（灰色橫條），中間溝槽不通。</text>')
a('<text x="24" y="78" font-size="13" fill="#475569">只畫第 12～31 排；列號以 ESP32 的 EN 腳在第 16 排為準，你的起點不同就整體平移。</text>')
a('<text x="24" y="96" font-size="13" fill="#475569">CC2500 模組是 2.0 mm 排針、插不進麵包板：用 <tspan font-weight="700">2.0 mm 母頭 → 2.54 mm 公頭</tspan>杜邦線，一端套模組、一端插麵包板。</text>')

# boards
for x0, x1 in [(60, 320), (368, 628)]:
    a(f'<rect x="{x0}" y="{Y0-30}" width="{x1-x0}" height="{ry(R1)-Y0+48}" rx="8" fill="#ffffff" stroke="#cbd5e1"/>')
for tx in [(LB["e"] + LB["f"]) / 2, (RB["e"] + RB["f"]) / 2]:
    a(f'<rect x="{tx-12}" y="{Y0-22}" width="24" height="{ry(R1)-Y0+32}" fill="#e2e8f0"/>')
# connected strips
strips = []
for r in range(R0, R1 + 1):
    y = ry(r)
    for B in (LB, RB):
        strips.append(f'M{B["a"]-2} {y}H{B["e"]+2}M{B["f"]-2} {y}H{B["j"]+2}')
a(f'<path d="{"".join(strips)}" stroke="#e2e8f0" stroke-width="8" stroke-linecap="round" fill="none"/>')
holes = []
for r in range(R0, R1 + 1):
    y = ry(r)
    for B in (LB, RB):
        for c, x in B.items():
            holes.append(f'<rect x="{x-2}" y="{y-2}" width="4" height="4" fill="#94a3b8"/>')
a("<g>" + "".join(holes) + "</g>")
# labels: column letters and row numbers
for B, xl in ((LB, 46), (RB, 354)):
    for c, x in B.items():
        a(f'<text x="{x}" y="{Y0-36}" font-size="11" fill="#64748b" text-anchor="middle">{c}</text>')
    for r in range(R0, R1 + 1):
        if r % 2 == 0 or r in (16, 25, 29, 30):
            a(f'<text x="{xl+4}" y="{ry(r)+4}" font-size="10" fill="#94a3b8" text-anchor="middle">{r}</text>')
a(f'<text x="190" y="{ry(R1)+34}" font-size="12" fill="#64748b" text-anchor="middle">左板</text>')
a(f'<text x="498" y="{ry(R1)+34}" font-size="12" fill="#64748b" text-anchor="middle">右板</text>')

# ESP32 body
bx0, bx1 = LEFT_X - 12, RIGHT_X + 12
by0, by1 = ry(13) - 6, ry(30) + 34
a(f'<rect x="{bx0}" y="{by0}" width="{bx1-bx0}" height="{by1-by0}" rx="6" fill="#1e293b" opacity="0.93"/>')
a(f'<rect x="{bx0+20}" y="{by0+6}" width="{bx1-bx0-40}" height="40" rx="3" fill="#334155"/>')
a(f'<path d="M{bx0+28} {by0+38}v-24h12v18h12v-18h12v18h12v-18h12v24" stroke="#94a3b8" stroke-width="2.5" fill="none"/>')
a(f'<text x="{(bx0+bx1)/2}" y="{by0+64}" font-size="11" fill="#cbd5e1" text-anchor="middle">天線</text>')
a(f'<rect x="{bx0+28}" y="{ry(19)}" width="{bx1-bx0-56}" height="70" rx="4" fill="#475569"/>')
a(f'<text x="{(bx0+bx1)/2}" y="{ry(19)+32}" font-size="13" font-weight="700" fill="#f1f5f9" text-anchor="middle">ESP32</text>')
a(f'<text x="{(bx0+bx1)/2}" y="{ry(19)+50}" font-size="10" fill="#cbd5e1" text-anchor="middle">DevKit 30 pin</text>')
a(f'<rect x="{(bx0+bx1)/2-18}" y="{by1-14}" width="36" height="20" rx="3" fill="#cbd5e1"/>')
a(f'<text x="{(bx0+bx1)/2}" y="{by1+22}" font-size="11" fill="#475569" text-anchor="middle">USB</text>')

USED = {"D27": "#2563eb", "D23": "#eab308", "D19": "#16a34a", "D18": "#f97316", "RX2": "#a855f7", "D4": "#06b6d4",
        "GND": "#0f172a", "3V3": "#dc2626"}
for side, pins, x in (("L", LEFT_PINS, LEFT_X), ("R", RIGHT_PINS, RIGHT_X)):
    for i, name in enumerate(pins):
        r = 16 + i
        y = ry(r)
        used = (name in USED) and not (side == "L" and name == "GND")
        fill = "#fde047" if used else "#64748b"
        a(f'<circle cx="{x}" cy="{y}" r="4" fill="{fill}" stroke="#0f172a" stroke-width="0.8"/>')
        tx = x + 9 if side == "L" else x - 9
        anchor = "start" if side == "L" else "end"
        col = "#fde047" if used else "#94a3b8"
        wt = "700" if used else "400"
        disp = name + ("（GPIO16）" if name == "RX2" else "")
        a(f'<text x="{tx}" y="{y+3.5}" font-size="9.5" font-weight="{wt}" fill="{col}" text-anchor="{anchor}">{disp}</text>')

# CC2500 module (front view: chip side up, header holes at the bottom)
mx0, my0, mw, mh = 700, 130, 220, 320
a(f'<rect x="{mx0}" y="{my0}" width="{mw}" height="{mh}" rx="8" fill="#166534" stroke="#14532d" stroke-width="2"/>')
a(f'<path d="M{mx0+22} {my0+92}V{my0+22}H{mx0+70}V{my0+76}H{mx0+104}V{my0+22}H{mx0+150}V{my0+76}H{mx0+184}V{my0+22}H{mx0+200}" stroke="#a3e635" stroke-width="5" fill="none" opacity="0.65"/>')
a(f'<text x="{mx0+mw/2}" y="{my0+112}" font-size="11" fill="#dcfce7" text-anchor="middle">PCB 天線（別壓金屬）</text>')
a(f'<rect x="{mx0+60}" y="{my0+140}" width="56" height="56" rx="4" fill="#0f172a"/>')
a(f'<circle cx="{mx0+68}" cy="{my0+188}" r="3" fill="#475569"/>')
a(f'<text x="{mx0+88}" y="{my0+172}" font-size="10" fill="#e2e8f0" text-anchor="middle">CC2500</text>')
a(f'<rect x="{mx0+142}" y="{my0+132}" width="34" height="64" rx="4" fill="#cbd5e1"/>')
a(f'<text x="{mx0+159}" y="{my0+168}" font-size="8" fill="#334155" text-anchor="middle" transform="rotate(-90 {mx0+159} {my0+168})">26 MHz</text>')
a(f'<text x="{mx0+mw/2}" y="{my0+222}" font-size="11" fill="#dcfce7" text-anchor="middle">CC2500 模組 正面（看得到晶片那面）</text>')
HX = [mx0 + 56 + i * 36 for i in range(4)]
HY = [my0 + 258, my0 + 292]
hole_xy = {}
for row in range(2):
    for i in range(4):
        n = row * 4 + i + 1
        x, y = HX[i], HY[row]
        hole_xy[n] = (x, y)
        if n == 1:
            a(f'<rect x="{x-8}" y="{y-8}" width="16" height="16" fill="#e5e7eb" stroke="#9ca3af"/>')
        else:
            a(f'<circle cx="{x}" cy="{y}" r="8" fill="#e5e7eb" stroke="#9ca3af"/>')
        a(f'<text x="{x}" y="{y+3.5}" font-size="10" font-weight="700" fill="#0f172a" text-anchor="middle">{n}</text>')
a(f'<text x="{HX[0]-16}" y="{HY[0]+4}" font-size="10" fill="#dcfce7" text-anchor="end">上排</text>')
a(f'<text x="{HX[0]-16}" y="{HY[1]+4}" font-size="10" fill="#dcfce7" text-anchor="end">下排</text>')

# resistor across the right-board trench, row 30: d30 -> f30 ... use e30 (3V3 strip) to g30
step = "r"
r30 = ry(30)
rx_a, rx_b = RB["e"], RB["g"]
a(f'<path d="M{rx_a} {r30}H{rx_b}" stroke="#64748b" stroke-width="2"/>')
a(f'<rect x="{(rx_a+rx_b)/2-17}" y="{r30-7}" width="34" height="14" rx="6" fill="#e7c9a0" stroke="#a16207"/>')
for k, (dx, colr) in enumerate([(-10, "#f97316"), (-4, "#f97316"), (2, "#7c2d12"), (10, "#ca8a04")]):
    a(f'<rect x="{(rx_a+rx_b)/2+dx-1.5}" y="{r30-7}" width="3" height="14" fill="{colr}"/>')
a(f'<circle cx="{rx_a}" cy="{r30}" r="3.5" fill="#fde047" stroke="#0f172a" stroke-width="0.8"/>')
a(f'<circle cx="{rx_b}" cy="{r30}" r="3.5" fill="#fde047" stroke="#0f172a" stroke-width="0.8"/>')

# wires: module hole -> breadboard hole
WIRES = [
    # hole, target (x, y), color, label at target
    (1, (RB["i"], r30), "#dc2626", "VCC→i30（經 330 Ω 到 3V3）"),
    (8, (RB["e"], ry(29)), "#111827", "GND→e29"),
    (2, (RB["e"], ry(22)), "#f97316", "2→e22（D18）"),
    (3, (RB["e"], ry(16)), "#eab308", "3→e16（D23）"),
    (4, (RB["e"], ry(21)), "#16a34a", "4→e21（D19）"),
    (5, (LB["h"], ry(25)), "#2563eb", "5→h25（D27）"),
    (6, (RB["e"], ry(26)), "#06b6d4", "6→e26（D4）"),
    (7, (RB["e"], ry(25)), "#a855f7", "7→e25（RX2＝GPIO16）"),
]
for k, (n, (tx, ty), colr, lab) in enumerate(WIRES):
    step = f"p{n}"
    sx, sy = hole_xy[n]
    yl = my0 + mh + 14 + k * 7
    top = sy == HY[0]
    jog = f"L{sx+18} {sy+14}" if top else ""
    vx = sx + 18 if top else sx
    if n == 5:      # long wire to the left board: under both boards
        d = f"M{sx} {sy}{jog}V{yl}C{vx-140} {yl+70},{tx} {ry(R1)+230},{tx} {ty}"
    else:
        d = f"M{sx} {sy}{jog}V{yl}C{vx-90} {yl},{tx+110} {ty},{tx} {ty}"
    a(f'<path d="{d}" stroke="#0f172a" stroke-width="5.5" fill="none" stroke-linecap="round" opacity="0.25"/>')
    a(f'<path d="{d}" stroke="{colr}" stroke-width="3.5" fill="none" stroke-linecap="round"/>')
    a(f'<circle cx="{tx}" cy="{ty}" r="4.5" fill="{colr}" stroke="#0f172a" stroke-width="1"/>')
    a(f'<circle cx="{sx}" cy="{sy}" r="4" fill="{colr}" stroke="#0f172a" stroke-width="1"/>')

# label list on the right side under the module
step = ""
ly = 560
a(f'<text x="700" y="{ly}" font-size="14" font-weight="700" fill="#0f172a">8 條線（模組孔位 → 麵包板）</text>')
rows_txt = [
    ("#dc2626", "1 號 VCC", "右板 i30", "330 Ω 跨在 e30～g30，e30 和 3V3 相通"),
    ("#111827", "8 號 GND", "右板 e29", "和 ESP32 右排 GND 相通"),
    ("#f97316", "2 號", "右板 e22", "D18（GPIO18）"),
    ("#eab308", "3 號", "右板 e16", "D23（GPIO23）"),
    ("#16a34a", "4 號", "右板 e21", "D19（GPIO19）"),
    ("#2563eb", "5 號", "左板 h25", "D27（GPIO27，在 ESP32 左排）"),
    ("#06b6d4", "6 號", "右板 e26", "D4（GPIO4）"),
    ("#a855f7", "7 號", "右板 e25", "RX2（GPIO16）"),
]
for i, (colr, h, t, note) in enumerate(rows_txt):
    step = f"p{h[0]}"
    y = ly + 28 + i * 32
    a(f'<rect x="700" y="{y-9}" width="22" height="8" rx="3" fill="{colr}"/>')
    a(f'<text x="730" y="{y-1}" font-size="12.5" font-weight="700" fill="#0f172a">{h} → {t}</text>')
    a(f'<text x="730" y="{y+13}" font-size="10.5" fill="#64748b">{note}</text>')

# notes at the bottom
step = ""
ny = 896
notes = [
    "① 先插 ESP32（EN 腳在左板 j16、D23 在右板 d16），再插 330 Ω 電阻（e30～g30，跨過右板溝槽）。沒有電阻就把紅線直接插 e30。",
    "② 模組孔位編號：正面朝上（看得到晶片）、排針在下方，上排左→右 1（方形）～4，下排 5～8；電表已量出 1＝VCC、8＝GND。",
    "③ 2～7 號接哪支 GPIO 照圖就好，不用知道它是 SCLK 還是 SO：網頁按「掃描腳位」會自動找出來。",
    "④ 接好後只插 USB，不接任何電池；整個第 1 階段不發射無線電。紅線（VCC）千萬不要插到 VIN（5 V）。",
]
for i, t in enumerate(notes):
    a(f'<text x="24" y="{ny + i*22}" font-size="12.5" fill="#334155">{t}</text>')
a('</svg>')
open(OUT, "w", encoding="utf-8").write("\n".join(x for x in o if x))
print("ok", OUT)
