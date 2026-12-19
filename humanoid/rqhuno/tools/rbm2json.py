"""RQ-HUNO 原廠動作檔（MotionBuilder *.rbm）→ ESP32 @goto 用的關鍵影格 JSON。

rbm 是純文字、冒號分隔：
  表頭 … :<名稱長>:<名稱>:… :<舵機數>:4: 接著每顆「ID:P:D:I:1:初始值」
  每個場景 「序號:名稱長:名稱:影格數:毫秒:0:」接著每顆「ID:起點:終點:扭力:?:?」
原廠控制器在播放時會再加上每台機器人自己的「零點調整」（存在控制器裡），
ESP32 直驅拿不到那份調整 → 這裡用「我們手擺的立正」減「原廠 zeromotion」當每顆的零點差補回去：
  我們的值 = rbm 值 + (我們的立正 − 原廠 zeromotion)
手臂這次手擺得跟原廠不同，零點差改用 0（第一次手擺的立正手臂跟 zeromotion 只差 ≤7 格）。

用法：py rbm2json.py <motion.rbm> <zeromotion.rbm> <stand.json> <輸出.json>
"""
import json
import sys
from pathlib import Path

N = 16
ARM_IDS = range(10, 16)


def parse_rbm(path):
    tok = Path(path).read_text(encoding="latin-1").strip().split(":")
    # 找第一個場景：「NNN:長度:Scene…」，場景名都以 Scene / mScene 開頭
    scenes = []
    i = 0
    while i < len(tok):
        t = tok[i]
        if i >= 2 and (t.startswith("Scene") or t.startswith("mScene")) and tok[i - 1].isdigit():
            name, frames, ms = t, int(tok[i + 1]), int(tok[i + 2])
            j = i + 4
            start, end, torq = [None] * N, [None] * N, [None] * N
            while j + 5 < len(tok) and tok[j].isdigit() and len(tok[j]) <= 3 and int(tok[j]) < 32:
                sid = int(tok[j])
                if sid < N:
                    start[sid], end[sid], torq[sid] = int(tok[j + 1]), int(tok[j + 2]), int(tok[j + 3])
                j += 6
                if sid == N - 1 or (j < len(tok) and not tok[j].isdigit()):
                    break
            scenes.append({"name": name, "frames": frames, "ms": ms, "start": start, "end": end, "torq": torq})
            i = j
        else:
            i += 1
    return scenes


def main():
    motion, zero, stand_path, out = sys.argv[1:5]
    sc = parse_rbm(motion)
    z = parse_rbm(zero)[0]["end"]
    stand = json.loads(Path(stand_path).read_text(encoding="utf-8"))["pos"]
    stand = [int(stand[str(i)]) for i in range(N)]
    off = [0 if i in ARM_IDS else stand[i] - z[i] for i in range(N)]

    def m(vals):
        return [max(0, min(254, vals[i] + off[i])) for i in range(N)]

    basic = m(sc[0]["start"])
    keys = [{"name": "立正", "ms": 0, "torq": 2, "pos": stand},
            {"name": "原廠基本姿勢（微蹲）", "ms": 1500, "torq": 2, "pos": basic}]
    for s in sc:
        keys.append({"name": s["name"], "ms": s["ms"], "torq": min(t for t in s["torq"] if t is not None),
                     "pos": m(s["end"])})
    keys.append({"name": "立正", "ms": 1500, "torq": 2, "pos": stand})
    res = {
        "name": Path(motion).stem,
        "source": Path(motion).name,
        "offset": off,
        "note": "我們的值 = rbm 值 + offset（offset＝我們立正−原廠 zeromotion，手臂用 0）；ms 是原廠時間，播放可放慢",
        "keys": keys,
    }
    Path(out).write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")
    print("offset", off)
    for k in keys:
        print(f'{k["name"]:<14}{k["ms"]:>6} t{k["torq"]}  ' + " ".join(f"{v:3d}" for v in k["pos"]))


if __name__ == "__main__":
    main()
