"""把 KiCad 匯出的電路圖 SVG 標上步驟（data-s），給 assets/wire-steps.js 用。
用法：python tag_steps.py KiCad匯出.svg wiring.svg
只加標記、把每個字的筆畫併成一筆 path；線和零件的位置都不動。重畫電路圖後要重跑，
模組有搬動就改下面的 BOX（單位是 A3 圖寬 = 2000 的座標）。"""
import re
import sys
import xml.etree.ElementTree as ET

K = 419.989 / 2000
# 模組外框範圍 → 步驟（M1 的馬達腳、編碼器腳分屬兩步；左右多留 7，含「不接」的 ✕）
BOX = [((97, 140, 194, 220), 'power'), ((97, 260, 194, 342), 'power'), ((387, 152, 460, 208), 'power'),
       ((387, 273, 460, 330), 'power'), ((472, 372, 562, 426), 'power'),
       ((1311, 166, 1447, 317), 'motor'), ((1718, 130, 1828, 245), 'motor enc'), ((1718, 322, 1828, 402), 'servo'),
       ((150, 638, 268, 753), 'tof'), ((452, 638, 570, 753), 'tof'), ((754, 638, 872, 753), 'tof'),
       ((1057, 626, 1175, 765), 'imu'), ((1391, 638, 1501, 765), 'line'), ((1729, 626, 1840, 692), 'cam')]
# 模組外的線與標籤範圍 → 步驟
AREA = [((85, 140, 640, 345), 'power'), ((395, 385, 615, 412), 'power'), ((95, 433, 525, 492), 'power'),
        ((1234, 166, 1512, 317), 'motor'), ((1645, 145, 1720, 174), 'motor'), ((1645, 174, 1720, 222), 'enc'),
        ((1620, 335, 1720, 385), 'servo'), ((80, 655, 160, 720), 'tof'), ((380, 655, 460, 720), 'tof'),
        ((680, 655, 762, 720), 'tof'), ((995, 640, 1065, 735), 'imu'), ((1318, 655, 1392, 742), 'line'),
        ((1660, 640, 1730, 675), 'cam')]
# ESP32 兩側：每支腳一條線，依高度分（y 上限, 步驟）
LEFT = [(255, 'line'), (303, 'motor'), (340, 'servo'), (372, 'power')]
RIGHT = [(206, 'tof imu'), (243, 'tof imu'), (267, 'enc'), (315, 'tof'), (372, 'power')]
NOTE = {'ESP32-CAM': 'cam', '影像用 WiFi': 'cam', 'C1 靠近': 'power', '+5V、+5VP': 'power', 'VL53L0X 開機': 'tof', 'TT 馬達額定': 'motor', 'B 通道': 'motor',
        'MPU6050 的': 'imu line'}


def bbox(e):
    P = []
    for x in e.iter():
        t = x.tag.split('}')[1]
        if t == 'path':
            d = x.get('d')
            if 'A' in d:                                   # 接點圓弧：只取起點
                d = d[:d.index('A')]
            v = [float(a) for a in re.findall(r'-?\d+\.\d+', d)]
            P += list(zip(v[::2], v[1::2]))
        elif t == 'rect':
            a, b, w, h = (float(x.get(k)) for k in ('x', 'y', 'width', 'height'))
            P += [(a, b), (a + w, b + h)]
    return [f(p[i] for p in P) / K for f, i in ((min, 0), (min, 1), (max, 0), (max, 1))]


def inside(b, r, m=1.5):
    return b[0] >= r[0] - m and b[1] >= r[1] - m and b[2] <= r[2] + m and b[3] <= r[3] + m


def step(e, color):
    """回傳 (步驟, 是否為模組)；'' 表示一直顯示。"""
    desc = next((d.text or '' for d in e.iter() if d.tag.endswith('desc')), '')
    if not any(x.tag.endswith(('path', 'rect')) for x in e.iter()):   # 標題欄的空字串
        return '', False
    b = bbox(e)
    if color == '#0000C2':
        return next((s for k, s in NOTE.items() if desc.startswith(k)), ''), False
    if b[0] < 59 or b[2] > 1937 or b[1] < 80 or b[3] > 935 or b[2] - b[0] > 1000:      # 圖框、標題欄
        return '', False
    for r, s in BOX:
        if inside(b, r):
            return s, True
    if inside(b, (850, 160, 1024, 392)):                    # ESP32 本體
        return '', False
    for r, s in AREA:
        if inside(b, r):
            return s, False
    y = b[3]
    for (x0, x1), rows in (((760, 854), LEFT), ((1020, 1105), RIGHT)):
        if b[0] >= x0 and b[2] <= x1 and y < 375:
            return next(s for lim, s in rows if (b[1] + b[3]) / 2 < lim), False
    if color == '#000084':                                  # 沒接的腳（✕）
        return '', False
    raise SystemExit(f'不知道屬於哪一步：{desc!r} {[round(v) for v in b]} {color}')


def main(src, dst):
    ET.register_namespace('', 'http://www.w3.org/2000/svg')
    t = open(src, encoding='utf-8').read()
    r = ET.fromstring(t)
    N = '{http://www.w3.org/2000/svg}'
    for g in r.iter(N + 'g'):                               # 每個字的筆畫併成一筆
        if g.get('class') == 'stroked-text':
            ps = g.findall(N + 'path')
            for p in ps[1:]:
                g.remove(p)
            if ps:
                ps[0].set('d', ' '.join(' '.join(p.get('d').split()) for p in ps))
    out = []
    for e in list(r):
        if e.tag != N + 'g' or not len(e):
            out.append(e)
            continue
        st = ' '.join(e.get('style').split())
        m = re.search(r'stroke:(#\w+)', st)
        color, kids, hold, run = m[1] if m else '', list(e), [], None
        for k in kids:
            e.remove(k)
        groups = []
        for k in kids:
            if k.tag == N + 'text':                         # 透明的搜尋用文字，跟著後面的筆畫走
                hold.append(k)
                continue
            s = ('', False) if e is r[3] or 'F5F4EF' in st else step(k, color)
            if s != run:
                groups.append((s, []))
                run = s
            groups[-1][1].extend(hold + [k])
            hold = []
        for (s, mod), ks in groups:
            n = ET.Element(N + 'g', {'style': st})
            if s:
                n.set('data-s', s)
                if mod:
                    n.set('data-m', '')
            n.extend(ks)
            out.append(n)
    for e in list(r):
        r.remove(e)
    r.extend(out)
    for e in r.iter():
        e.tail = '\n'
        if e.text and not e.text.strip():
            e.text = None
    open(dst, 'w', encoding='utf-8', newline='\n').write(ET.tostring(r, encoding='unicode').replace(' />', '/>') )


if __name__ == '__main__':
    main(*sys.argv[1:3])
