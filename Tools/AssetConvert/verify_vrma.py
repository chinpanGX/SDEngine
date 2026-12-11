"""書き出した .vrma を、元の BVH とは別の経路で読み直して検証し、骨格の画像を出す。

使い方: python -I -X utf8 verify_vrma.py 変換後.vrma 元.bvh 出力.png
"""
import json
import math
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bvhlib as L
import tpose_fit as F


def load_glb(path):
    with open(path, "rb") as f:
        d = f.read()
    magic, ver, total = struct.unpack_from("<4sII", d, 0)
    assert magic == b"glTF" and ver == 2 and total == len(d), "GLB のヘッダが不正"
    n, t = struct.unpack_from("<II", d, 12)
    assert t == 0x4E4F534A
    g = json.loads(d[20:20 + n].decode("ascii"))
    off = 20 + n
    n2, t2 = struct.unpack_from("<II", d, off)
    assert t2 == 0x004E4942
    return g, d[off + 8:off + 8 + n2]


def read_acc(g, blob, i):
    a = g["accessors"][i]
    bv = g["bufferViews"][a["bufferView"]]
    comp = {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[a["type"]]
    assert a["componentType"] == 5126 and (bv.get("byteOffset", 0) + a.get("byteOffset", 0)) % 4 == 0
    vals = struct.unpack_from("<%df" % (a["count"] * comp), blob, bv.get("byteOffset", 0) + a.get("byteOffset", 0))
    return [list(vals[k * comp:(k + 1) * comp]) for k in range(a["count"])]


def read_anim(g, blob):
    """最初のアニメーションの (回転 {ノード: [quat]}, 移動 {ノード: [xyz]}, キーの時間)。"""
    anim = g["animations"][0]
    rot, trans = {}, {}
    times = None
    for ch in anim["channels"]:
        s = anim["samplers"][ch["sampler"]]
        assert s.get("interpolation") == "LINEAR"
        times = [x[0] for x in read_acc(g, blob, s["input"])]
        out = read_acc(g, blob, s["output"])
        (rot if ch["target"]["path"] == "rotation" else trans)[ch["target"]["node"]] = out
    return rot, trans, times


def check_contract(g, rot, trans):
    """約束事の確認（単位クォータニオン、移動は Hips だけ、レストに回転とスケールが無い）。"""
    nodes = g["nodes"]
    assert all(abs(math.sqrt(sum(x * x for x in q)) - 1) < 1e-5 for qs in rot.values() for q in qs), "単位クォータニオンでない"
    assert set(trans) == {0} and nodes[0]["name"] == "Hips", "移動は Hips だけのはず"
    assert all("rotation" not in nd and "scale" not in nd for nd in nodes), "レストに回転やスケールがある"


def main(vrma, bvh, png):
    g, blob = load_glb(vrma)
    nodes = g["nodes"]
    parent = {}
    for i, nd in enumerate(nodes):
        for c in nd.get("children", []):
            parent[c] = i
    hb = g["extensions"]["VRMC_vrm_animation"]["humanoid"]["humanBones"]
    node_name = {v["node"]: k for k, v in hb.items()}
    rot, trans, times = read_anim(g, blob)
    nfr = len(times)
    print(f"読み直し: ノード {len(nodes)}、フレーム {nfr}、時間 {times[0]}..{times[-1]:.6f} 秒")
    check_contract(g, rot, trans)
    ok_tpose = True

    def world(frame):
        """各ノードの (世界の回転, 世界の位置)。レストは無回転なので、回転はクォータニオンを順にかける。"""
        R, P = {}, {}
        for i in range(len(nodes)):  # 親が先に並んでいる
            q = L.quat_to_mat(rot[i][frame]) if i in rot else L.I3
            tr = trans[i][frame] if i in trans else nodes[i].get("translation", [0, 0, 0])
            if i in parent:
                p = parent[i]
                R[i] = L.mm(R[p], q)
                w = L.mv(R[p], tr)
                P[i] = [P[p][k] + w[k] for k in range(3)]
            else:
                R[i], P[i] = q, list(tr)
        return R, P

    # 1. BVH の FK との突き合わせ（腰の位置から、joint_Root の移動を除いた姿勢）
    joints, ftime, frames = L.parse_bvh(bvh)
    idx = {j["name"]: k for k, j in enumerate(joints) if not j["end"]}
    assert len(frames) == nfr
    rev = {v: k for k, v in F.HUMAN.items()}
    worst = 0.0
    for f in range(nfr):
        _, P = world(f)
        _, bp = L.fk(joints, frames[f])
        for i, nm in node_name.items():
            ref = [x * 0.01 for x in bp[idx[rev[nm]]]]
            worst = max(worst, max(abs(P[i][k] - ref[k]) for k in range(3)))
    print(f"1. 関節の位置の食い違い（BVH の FK との最大の差）: {worst * 1000:.4f} mm")

    # 2. 向きの妥当性（正規化した世界の回転で見る。T ポーズに対する、体の向きの変化）
    by = {nm: i for i, nm in node_name.items()}
    stats = {}

    def ang(a, b):
        c = sum(x * y for x, y in zip(a, b))
        return math.degrees(math.acos(max(-1, min(1, c))))

    for f in range(nfr):
        R, P = world(f)
        d = lambda nm, v: L.mv(R[by[nm]], v)
        stats.setdefault("腰の前（+Z）からのずれ", []).append(ang(d("hips", (0, 0, 1)), (0, 0, 1)))
        stats.setdefault("頭の上（+Y）からのずれ", []).append(ang(d("head", (0, 1, 0)), (0, 1, 0)))
        for s, sx in (("left", 1), ("right", -1)):
            ua = d(s + "UpperArm", (sx, 0, 0))   # T ポーズでは腕は ±X。下がった腕は −Y 側
            la = d(s + "LowerArm", (sx, 0, 0))
            stats.setdefault(f"{s}: 上腕の向きの高さ(y)", []).append(ua[1])
            stats.setdefault(f"{s}: ひじの曲がり(度)", []).append(ang(ua, la))
            # ひじは前へ曲がる: 前腕の先は、上腕より前（+z）にある
            stats.setdefault(f"{s}: 前腕が上腕より前(z差)", []).append(la[2] - ua[2])
            ul = d(s + "UpperLeg", (0, -1, 0))
            ll = d(s + "LowerLeg", (0, -1, 0))
            stats.setdefault(f"{s}: ひざの曲がり(度)", []).append(ang(ul, ll))
            # ひざは後ろへ曲がる: 下腿の先は、大腿より後ろ（−z）にある
            stats.setdefault(f"{s}: 下腿が大腿より後ろ(z差)", []).append(ll[2] - ul[2])
    print("2. 向きの妥当性（全フレームの min / 平均 / max）")
    for k, v in stats.items():
        print(f"   {k:28s} {min(v):7.2f} / {sum(v) / len(v):7.2f} / {max(v):7.2f}")
    # 足が地面に着いているフレームの足の裏（正規化した向きで、足の「上」が +Y を向くか）
    for s in ("left", "right"):
        fo, to = by[s + "Foot"], by[s + "Toes"]
        best = min(range(nfr), key=lambda f: world(f)[1][fo][1] + world(f)[1][to][1])
        R, P = world(best)
        up = L.mv(R[fo], (0, 1, 0))
        print(f"   {s}: 足が水平に着くフレーム f{best} での、足の上の向きの +Y からのずれ {ang(up, (0, 1, 0)):.1f} 度")

    # 3. ループ（最後と最初）
    d0 = max(L.angle_between(L.quat_to_mat(rot[i][0]), L.quat_to_mat(rot[i][-1])) for i in rot)
    h0, h1 = trans[0][0], trans[0][-1]
    print(f"3. ループ: 最初と最後のフレームの回転の最大の差 {d0:.4f} 度、腰の位置の差 {max(abs(a - b) for a, b in zip(h0, h1)) * 1000:.4f} mm")

    # 4. 画像
    draw(png, nodes, parent, node_name, world, nfr)
    print("画像:", png)


def color_of(name):
    if name.startswith("left"):
        return (215, 60, 60)
    if name.startswith("right"):
        return (50, 100, 220)
    return (30, 30, 30)


def draw(png, nodes, parent, node_name, world, nfr):
    PW, PH, scale, ground = 190, 290, 150.0, 268
    frames_to_show = [None, 0, 4, 8, 12, 16, 20, 24]  # None は T ポーズ（無回転）
    W, H = PW * len(frames_to_show), PH * 2
    img = [bytearray([255] * (W * 3)) for _ in range(H)]

    def put(x, y, c, r=1):
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                xx, yy = x + dx, y + dy
                if 0 <= xx < W and 0 <= yy < H:
                    img[yy][xx * 3:xx * 3 + 3] = bytes(c)

    def line(x0, y0, x1, y1, c, r=1):
        n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for t in range(n + 1):
            put(round(x0 + (x1 - x0) * t / n), round(y0 + (y1 - y0) * t / n), c, r)

    for col, fr in enumerate(frames_to_show):
        if fr is None:
            # T ポーズ: 全ノードの回転を無回転にした姿勢
            P = {}
            for i, nd in enumerate(nodes):
                tr = nd.get("translation", [0, 0, 0])
                P[i] = [P[parent[i]][k] + tr[k] for k in range(3)] if i in parent else list(tr)
        else:
            P = world(fr)[1]
        for row, proj in ((0, lambda p: (p[0], p[1])), (1, lambda p: (p[2], p[1]))):
            ox = col * PW + PW // 2
            oy = row * PH
            line(col * PW + 8, oy + ground, (col + 1) * PW - 8, oy + ground, (190, 190, 190))
            for i in range(len(nodes)):
                if i in parent:
                    a, b = proj(P[parent[i]]), proj(P[i])
                    c = color_of(node_name.get(i, ""))
                    line(round(ox + a[0] * scale), round(oy + ground - a[1] * scale),
                         round(ox + b[0] * scale), round(oy + ground - b[1] * scale), c, 1)
            hx, hy = proj(P[0])
            put(round(ox + hx * scale), round(oy + ground - hy * scale), (0, 0, 0), 3)
        # 区切り線
        for y in range(H):
            put(col * PW, y, (225, 225, 225), 0)

    raw = b"".join(b"\x00" + bytes(r) for r in img)

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    with open(png, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3])
