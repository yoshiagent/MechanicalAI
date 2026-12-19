"""在原廠 walkF（快速小碎步、幾乎不換重心）加入「先換重心再出腳」。

2026-12-19 實測方向：微蹲時 ID 0、5（髖側向）、ID 4、9（腳踝側向）四顆一起加 → 身體往左移到左腳上。
原廠一輪：Scene_1~3＝右腳抬起前跨落地，mScene_1~3＝左腳。
加上側移後：
  重心移左（basic＋L） → Scene_1~3（全程＋L，右腳擺動） → 重心移右（Scene_3 −L）
  → mScene_1~3（全程 −L，左腳擺動） → 回基本（0）
走路循環＝輸出 keys 的 2..9；10＝回基本；11＝回立正。

用法：py add_sway.py <walkF.json> <輸出.json> [L=8] [換重心毫秒=150]
"""
import json
import sys
from pathlib import Path

ROLL = (0, 5, 4, 9)


def sway(pos, d):
    p = list(pos)
    for i in ROLL:
        p[i] = max(0, min(254, p[i] + d))
    return p


def main():
    src, out = sys.argv[1], sys.argv[2]
    L = int(sys.argv[3]) if len(sys.argv) > 3 else 8
    sms = int(sys.argv[4]) if len(sys.argv) > 4 else 150
    j = json.loads(Path(src).read_text(encoding="utf-8"))
    k = {x["name"]: x for x in j["keys"]}
    stand, basic = j["keys"][0], j["keys"][1]
    t = basic["torq"]
    keys = [stand, basic,
            {"name": "重心移左", "ms": sms, "torq": t, "pos": sway(basic["pos"], +L)}]
    for n in ("Scene_1", "Scene_2", "Scene_3"):
        keys.append({**k[n], "name": n + "+L", "pos": sway(k[n]["pos"], +L)})
    keys.append({"name": "重心移右", "ms": sms, "torq": t, "pos": sway(k["Scene_3"]["pos"], -L)})
    for n in ("mScene_1", "mScene_2", "mScene_3"):
        keys.append({**k[n], "name": n + "-L", "pos": sway(k[n]["pos"], -L)})
    keys.append({"name": "回基本", "ms": sms, "torq": t, "pos": basic["pos"]})
    keys.append({**j["keys"][-1]})
    res = {**j, "name": j["name"] + "_sway", "sway": {"L": L, "ms": sms, "ids": ROLL},
           "note": j["note"] + "；加側移：循環 keys 2..9，10 回基本，11 回立正", "keys": keys}
    Path(out).write_text(json.dumps(res, ensure_ascii=False, indent=1), encoding="utf-8")
    for i, x in enumerate(keys):
        print(f'{i:2d} {x["name"]:<10}{x["ms"]:>6}  ' + " ".join(f"{v:3d}" for v in x["pos"]))


if __name__ == "__main__":
    main()
