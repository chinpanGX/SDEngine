"""立った姿勢の向きを求め、そこから T ポーズでの各骨の向き T_B を作る。

考え方:
- 骨ごとに「骨の軸 a_B（子の方向、ローカル座標）」が分かる。
- 立った姿勢（背筋が伸び、腕は下がり、前を向く）では、各骨の向きは座標軸に近い。
  そこで、骨の軸が期待の向き（上、下、前、横）を向く、座標軸に揃った 24 通りのうち、
  全フレームの実際の向きにいちばん近いものを S_B とする。軸まわりのねじれは、これで決まる。
- 足とつま先だけは、足の裏が水平に着いているときの骨が、水平ではなく斜め下を向く（足首が高いため）。
  足首とつま先の関節がいちばん低いフレームの、骨の傾き（下向きが正）を、S_B に X 軸まわりの回転として足す。
- 腕は、下がった姿勢（S_B）から、Z 軸まわりに 90 度（左は +、右は −）開いて T ポーズにする。
- T ポーズでの向き: T_B = Tcorr_B * S_B
"""
import math
import bvhlib as L

HUMAN = {
    "Hips": "hips", "Spine": "spine", "Chest": "chest", "Neck": "neck", "Head": "head",
    "Shoulder_L": "leftShoulder", "UpperArm_L": "leftUpperArm", "LowerArm_L": "leftLowerArm", "Hand_L": "leftHand",
    "Shoulder_R": "rightShoulder", "UpperArm_R": "rightUpperArm", "LowerArm_R": "rightLowerArm", "Hand_R": "rightHand",
    "UpperLeg_L": "leftUpperLeg", "LowerLeg_L": "leftLowerLeg", "Foot_L": "leftFoot", "Toes_L": "leftToes",
    "UpperLeg_R": "rightUpperLeg", "LowerLeg_R": "rightLowerLeg", "Foot_R": "rightFoot", "Toes_R": "rightToes",
}

UP, DOWN, FWD = (0.0, 1.0, 0.0), (0.0, -1.0, 0.0), (0.0, 0.0, 1.0)
LEFT, RIGHT = (1.0, 0.0, 0.0), (-1.0, 0.0, 0.0)  # キャラクターの左は +X（前を向いて）

# 立った姿勢で、骨の軸が向く方向
STAND_DIR = {
    "Hips": UP, "Spine": UP, "Chest": UP, "Neck": UP, "Head": UP,
    "Shoulder_L": LEFT, "Shoulder_R": RIGHT,
    "UpperArm_L": DOWN, "LowerArm_L": DOWN, "Hand_L": DOWN,
    "UpperArm_R": DOWN, "LowerArm_R": DOWN, "Hand_R": DOWN,
    "UpperLeg_L": DOWN, "LowerLeg_L": DOWN, "Foot_L": FWD, "Toes_L": FWD,
    "UpperLeg_R": DOWN, "LowerLeg_R": DOWN, "Foot_R": FWD, "Toes_R": FWD,
}
TCORR = {}
for _n in ("UpperArm_L", "LowerArm_L", "Hand_L"):
    TCORR[_n] = L.rot_axis("Z", 90.0)
for _n in ("UpperArm_R", "LowerArm_R", "Hand_R"):
    TCORR[_n] = L.rot_axis("Z", -90.0)


def bone_axis(joints, k):
    """ジョイント k の軸（ローカル）。最初の、長さが 0 でない子への向きの単位ベクトル。"""
    for c in joints[k]["children"]:
        o = joints[c]["offset"]
        n = math.sqrt(sum(x * x for x in o))
        if n > 1e-6:
            return [x / n for x in o]
    raise ValueError("軸を決められない: " + joints[k]["name"])


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def flat_foot_pitch(joints, frames, idx, side, rots_all, poss_all):
    """足首とつま先の関節の高さの和がいちばん小さいフレーム（足の裏が水平に着いている）での、
    足の骨とつま先の骨の傾き（度、下向きが正）を返す。"""
    fo, to = idx["Foot_" + side], idx["Toes_" + side]
    best = min(range(len(frames)), key=lambda f: poss_all[f][fo][1] + poss_all[f][to][1])
    out = {}
    for nm, k in (("Foot_" + side, fo), ("Toes_" + side, to)):
        a = bone_axis(joints, k)
        d = L.mv(rots_all[best][k], a)
        out[nm] = math.degrees(math.asin(max(-1.0, min(1.0, -d[1]))))
    return out, best


def fit(joints, frames):
    """戻り値: (T, report)。T は {名前: 3x3}。"""
    cubics = L.cubic_rotations()
    fks = [L.fk(joints, fr) for fr in frames]
    rots_all = [r for r, _ in fks]
    poss_all = [p for _, p in fks]
    idx = {j["name"]: k for k, j in enumerate(joints) if not j["end"]}
    pitch = {}
    flat_frame = {}
    for side in ("L", "R"):
        p, fr = flat_foot_pitch(joints, frames, idx, side, rots_all, poss_all)
        pitch.update(p)
        flat_frame[side] = fr
    T, report = {}, []
    for name in HUMAN:
        k = idx[name]
        a = bone_axis(joints, k)
        want = STAND_DIR[name]
        cands = [s for s in cubics if dot(L.mv(s, a), want) > 0.99]
        scored = []
        for s in cands:
            devs = [L.angle_between(s, rots_all[f][k]) for f in range(len(frames))]
            scored.append((sum(devs) / len(devs), max(devs), s))
        scored.sort(key=lambda x: x[0])
        mean, mx, s = scored[0]
        second = scored[1][0] if len(scored) > 1 else None
        if name in pitch:
            # X 軸まわり（左右の軸）に、下向きの傾きの分だけ回す。R_x(θ) は +Z を (0, -sinθ, cosθ) に動かす
            s = L.mm(L.rot_axis("X", pitch[name]), s)
            devs = [L.angle_between(s, rots_all[f][k]) for f in range(len(frames))]
            mean, mx = sum(devs) / len(devs), max(devs)
        t = L.mm(TCORR.get(name, L.I3), s)
        T[name] = t
        report.append({
            "name": name, "axis": a, "mean_dev": mean, "max_dev": mx, "second_best_mean": second,
            "S": s, "T": t, "t_dir": L.mv(t, a), "pitch": pitch.get(name),
        })
    return T, report, {"flat_frame": flat_frame, "pitch": pitch}
