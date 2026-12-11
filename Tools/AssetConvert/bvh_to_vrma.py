"""Bandai Namco の BVH（骨 22 本）を、VRM Animation (.vrma) に変換する。

使い方: python -I -X utf8 bvh_to_vrma.py 入力.bvh 出力.vrma [--fit-ref 基準.bvh] [--range 最初:最後]
        [--stretch 倍率] [--ping-pong] [--in-place]

- --fit-ref: T ポーズの当てはめに使う BVH（骨の名前と親子は入力と同じであること）。既定は入力（--range があれば区間）。
- --range: 書き出すフレームの区間（0 から数え、両端を含む）。最初のキーの時間は 0。
- --stretch: キーの時間を倍率倍にする（キーの数は変えない）。
- --ping-pong: N 個のキーの後ろに、N-2 番から 0 番までを逆順に足す（2N-1 個）。
- --in-place: 腰の位置の水平成分（X と Z）を、最初のキーの値に留める。
- 加工の順は、区間、伸ばし、往復、その場。

- レストの姿勢を T ポーズ（各ノードの回転は無回転）に組み直す（tpose_fit.py の T_B）。
- joint_Root の移動と回転は捨てる（その場歩き）。腰（Hips）の位置は、BVH の Hips のチャンネルの値。
- 単位はメートル（BVH はセンチメートルなので 0.01 倍）。
- フレームは、全部（最後のフレームを含む）書く。最後が最初と同じなら、時間 0..N/fps でループできる。
"""
import argparse
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bvhlib as L
import tpose_fit as F

SCALE = 0.01
COPYRIGHT = ("Motion data (c) 2022 Bandai Namco Research Inc., licensed under CC BY-NC 4.0 "
             "(https://creativecommons.org/licenses/by-nc/4.0/). "
             "Source: Bandai-Namco-Research-Motiondataset, file %s. "
             "Changes: converted from BVH to VRM Animation (.vrma); rest pose rebuilt as a T-pose; "
             "root translation of joint_Root removed.")


def parse_args(argv):
    ap = argparse.ArgumentParser(description="BVH を VRM Animation (.vrma) に変換する")
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--fit-ref", help="T ポーズの当てはめに使う BVH")
    ap.add_argument("--range", help="最初:最後（0 から数え、両端を含む）")
    ap.add_argument("--in-place", action="store_true", help="腰の水平の位置を最初のキーに留める")
    ap.add_argument("--ping-pong", action="store_true", help="逆再生を後ろに足して往復にする")
    ap.add_argument("--stretch", type=float, default=1.0, help="時間の倍率（0 より大きい）")
    a = ap.parse_args(argv)
    if not a.stretch > 0:
        ap.error("--stretch は 0 より大きい値: %r" % a.stretch)
    if a.range is not None:
        try:
            first, last = (int(x) for x in a.range.split(":"))
        except ValueError:
            ap.error("--range は 最初:最後 の形: %r" % a.range)
        a.range = (first, last)
    return a, ap


def skeleton(joints):
    """骨の名前と親の名前の列（基準と入力が同じ骨格かを比べる）。"""
    return [(j["name"], joints[j["parent"]]["name"] if j["parent"] >= 0 else None) for j in joints]


def main(argv=None):
    args, ap = parse_args(argv)
    src, dst = args.src, args.dst
    joints, ftime, frames = L.parse_bvh(src)
    edits = []
    if args.range is not None:
        first, last = args.range
        if not 0 <= first <= last < len(frames):
            ap.error("--range %d:%d が BVH のフレームの範囲 0:%d の外" % (first, last, len(frames) - 1))
        frames = frames[first:last + 1]
        edits.append("frames %d-%d of the source" % (first, last))
    if args.fit_ref is not None:
        rj, _, rframes = L.parse_bvh(args.fit_ref)
        if skeleton(rj) != skeleton(joints):
            ap.error("--fit-ref の骨の名前か親子が入力と違う: %s" % args.fit_ref)
        T, report, info = F.fit(rj, rframes)  # 基準は変換の方法の選択で、データの加工ではないので記述しない
    else:
        T, report, info = F.fit(joints, frames)
    idx = {j["name"]: k for k, j in enumerate(joints) if not j["end"]}
    names = [j["name"] for j in joints if not j["end"] and j["name"] in F.HUMAN]  # BVH の順（親が先）
    assert names[0] == "Hips"
    node_of = {n: i for i, n in enumerate(names)}

    # joint_Root は、回転 0、T ポーズの向きは単位行列とする
    root = joints[0]
    assert root["name"] == "joint_Root"
    for fr in frames:
        for n, ch in enumerate(root["channels"]):
            if ch.endswith("rotation"):
                assert abs(fr[root["col"] + n]) < 1e-6, "joint_Root が回転している"

    # ---- ノード（T ポーズの階層）。回転は無回転。移動は 親の T 向き * 子の OFFSET ----
    nodes = []
    for n in names:
        k = idx[n]
        par = joints[k]["parent"]
        pname = joints[par]["name"]
        if n == "Hips":
            tr = [x * SCALE for x in joints[k]["offset"]]  # joint_Root は単位行列
        else:
            tr = [x * SCALE for x in L.mv(T[pname], joints[k]["offset"])]
        nodes.append({"name": n, "translation": [round(x, 7) for x in tr], "children": []})
    for n in names:
        if n != "Hips":
            pname = joints[joints[idx[n]]["parent"]]["name"]
            nodes[node_of[pname]]["children"].append(node_of[n])
    for nd in nodes:
        if not nd["children"]:
            del nd["children"]

    # ---- アニメーション ----
    nframes = len(frames)
    fps = round(1.0 / ftime)
    assert abs(1.0 / ftime - fps) < 0.05, "フレームレートが整数でない: %r" % (1.0 / ftime)
    ftime = 1.0 / fps  # BVH の 0.0333333 のような丸めた値を使わず、整数の fps から時間を作る
    rot_tracks = {n: [] for n in names}
    hips_track = []
    for f, fr in enumerate(frames):
        rots, _ = L.fk(joints, fr)
        W = {n: L.mm(rots[idx[n]], L.tr(T[n])) for n in names}  # 正規化した世界の回転
        for n in names:
            if n == "Hips":
                local = W[n]
            else:
                pname = joints[joints[idx[n]]["parent"]]["name"]
                local = L.mm(L.tr(W[pname]), W[n])
            rot_tracks[n].append(L.mat_to_quat(local))
        hj = joints[idx["Hips"]]
        pos = [fr[hj["col"] + c] for c, ch in enumerate(hj["channels"]) if ch.endswith("position")]
        order = [ch[0] for ch in hj["channels"] if ch.endswith("position")]
        p = [0.0, 0.0, 0.0]
        for a, v in zip(order, pos):
            p["XYZ".index(a)] = v * SCALE
        hips_track.append(p)

    # ---- キーの列への加工（区間は上で切った。順は 伸ばし、往復、その場） ----
    if args.stretch != 1.0:
        edits.append("time stretched x%g" % args.stretch)
    if args.ping_pong:
        back = list(range(nframes - 2, -1, -1))
        for n in names:
            rot_tracks[n] += [list(rot_tracks[n][i]) for i in back]
        hips_track += [list(hips_track[i]) for i in back]
        nframes = len(hips_track)
        edits.append("played forward then backward (ping-pong)")
    if args.in_place:
        hx, hz = hips_track[0][0], hips_track[0][2]
        hips_track = [[hx, p[1], hz] for p in hips_track]
        edits.append("horizontal hips motion removed (in place)")
    times = [f * ftime * args.stretch for f in range(nframes)]
    # クォータニオンの符号をそろえる（補間が長い側を回らないように）。加工のあとにかける
    for n in names:
        q = rot_tracks[n]
        for i in range(1, len(q)):
            if sum(a * b for a, b in zip(q[i - 1], q[i])) < 0:
                q[i] = [-x for x in q[i]]

    # ---- GLB ----
    blob = bytearray()
    views, accessors = [], []

    def add(values, comp_type, count, with_minmax=False):
        flat = [x for v in values for x in (v if isinstance(v, (list, tuple)) else [v])]
        off = len(blob)
        blob.extend(struct.pack("<%df" % len(flat), *flat))
        views.append({"buffer": 0, "byteOffset": off, "byteLength": len(flat) * 4})
        acc = {"bufferView": len(views) - 1, "componentType": 5126, "count": count, "type": comp_type}
        if with_minmax:
            acc["min"] = [min(flat)]
            acc["max"] = [max(flat)]
        accessors.append(acc)
        return len(accessors) - 1

    t_acc = add(times, "SCALAR", nframes, with_minmax=True)
    samplers, channels = [], []
    for n in names:
        a = add(rot_tracks[n], "VEC4", nframes)
        samplers.append({"input": t_acc, "output": a, "interpolation": "LINEAR"})
        channels.append({"sampler": len(samplers) - 1, "target": {"node": node_of[n], "path": "rotation"}})
    a = add(hips_track, "VEC3", nframes)
    samplers.append({"input": t_acc, "output": a, "interpolation": "LINEAR"})
    channels.append({"sampler": len(samplers) - 1, "target": {"node": node_of["Hips"], "path": "translation"}})

    gltf = {
        "asset": {"version": "2.0", "generator": "SDEngine bvh_to_vrma.py",
                  "copyright": COPYRIGHT % os.path.basename(src)
                  + ("" if not edits else " Further changes: " + "; ".join(edits) + ".")},
        "extensionsUsed": ["VRMC_vrm_animation"],
        "extensions": {"VRMC_vrm_animation": {
            "specVersion": "1.0",
            "humanoid": {"humanBones": {F.HUMAN[n]: {"node": node_of[n]} for n in names}},
        }},
        "scene": 0, "scenes": [{"nodes": [0]}],
        "nodes": nodes,
        "animations": [{"name": os.path.splitext(os.path.basename(src))[0], "samplers": samplers, "channels": channels}],
        "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blob)}],
    }
    js = json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    js += b" " * ((4 - len(js) % 4) % 4)
    blob.extend(b"\x00" * ((4 - len(blob) % 4) % 4))
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(dst, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<II", len(blob), 0x004E4942) + bytes(blob))
    print(f"書き出した: {dst} ({total} バイト)  キー {nframes}、長さ {times[-1]:.4f} 秒（毎秒 {1 / ftime:.0f} の BVH）、humanoid {len(names)} 本")
    print("T ポーズでの腰の高さ（メートル）:", nodes[0]["translation"][1])


if __name__ == "__main__":
    main()
