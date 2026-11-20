"""BVH の読み込み、順運動学（FK）、行列とクォータニオンの小さな道具。標準ライブラリだけで書く。"""
import math

I3 = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]


# ---- 行列 ------------------------------------------------------------
def mm(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def mv(a, v):
    return [sum(a[i][k] * v[k] for k in range(3)) for i in range(3)]


def tr(a):
    return [[a[j][i] for j in range(3)] for i in range(3)]


def rot_axis(axis, deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    if axis == "X":
        return [[1, 0, 0], [0, c, -s], [0, s, c]]
    if axis == "Y":
        return [[c, 0, s], [0, 1, 0], [-s, 0, c]]
    return [[c, -s, 0], [s, c, 0], [0, 0, 1]]


def angle_between(a, b):
    """2 つの回転行列の間の角度（度）。"""
    m = mm(tr(a), b)
    c = (m[0][0] + m[1][1] + m[2][2] - 1.0) / 2.0
    return math.degrees(math.acos(max(-1.0, min(1.0, c))))


def det3(a):
    return (a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
            - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
            + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]))


def cubic_rotations():
    """座標軸に揃った 24 通りの回転行列。"""
    import itertools
    out = []
    for perm in itertools.permutations(range(3)):
        for signs in itertools.product((1, -1), repeat=3):
            m = [[0.0] * 3 for _ in range(3)]
            for r in range(3):
                m[r][perm[r]] = float(signs[r])
            if abs(det3(m) - 1.0) < 1e-9:
                out.append(m)
    assert len(out) == 24
    return out


# ---- クォータニオン (x, y, z, w) ----------------------------------------
def mat_to_quat(m):
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        w = 0.25 * s
        x = (m[2][1] - m[1][2]) / s
        y = (m[0][2] - m[2][0]) / s
        z = (m[1][0] - m[0][1]) / s
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2
        w = (m[2][1] - m[1][2]) / s
        x = 0.25 * s
        y = (m[0][1] + m[1][0]) / s
        z = (m[0][2] + m[2][0]) / s
    elif m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2
        w = (m[0][2] - m[2][0]) / s
        x = (m[0][1] + m[1][0]) / s
        y = 0.25 * s
        z = (m[1][2] + m[2][1]) / s
    else:
        s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2
        w = (m[1][0] - m[0][1]) / s
        x = (m[0][2] + m[2][0]) / s
        y = (m[1][2] + m[2][1]) / s
        z = 0.25 * s
    n = math.sqrt(x * x + y * y + z * z + w * w)
    return [x / n, y / n, z / n, w / n]


def quat_to_mat(q):
    x, y, z, w = q
    return [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ]


# ---- BVH ---------------------------------------------------------------
def parse_bvh(path):
    """戻り値: (joints, frame_time, frames)。joints は辞書のリストで、End Site も含む。"""
    toks = open(path, encoding="utf-8").read().split()
    joints, stack, i = [], [], 0
    while toks[i] != "MOTION":
        t = toks[i]
        if t in ("ROOT", "JOINT"):
            joints.append({"name": toks[i + 1], "parent": stack[-1] if stack else -1, "channels": [], "end": False})
            i += 2
            continue
        if t == "End":
            joints.append({"name": "End", "parent": stack[-1], "channels": [], "end": True})
            i += 2
            continue
        if t == "{":
            stack.append(len(joints) - 1)
        elif t == "}":
            stack.pop()
        elif t == "OFFSET":
            joints[stack[-1]]["offset"] = [float(x) for x in toks[i + 1:i + 4]]
            i += 3
        elif t == "CHANNELS":
            n = int(toks[i + 1])
            joints[stack[-1]]["channels"] = toks[i + 2:i + 2 + n]
            i += 1 + n
        i += 1
    assert toks[i + 1] == "Frames:" and toks[i + 3] == "Frame" and toks[i + 4] == "Time:"
    nframes = int(toks[i + 2])
    ftime = float(toks[i + 5])
    vals = [float(x) for x in toks[i + 6:]]
    col = 0
    for j in joints:
        j["col"] = col
        col += len(j["channels"])
    assert len(vals) == nframes * col, (len(vals), nframes, col)
    frames = [vals[k * col:(k + 1) * col] for k in range(nframes)]
    for k, j in enumerate(joints):
        j["children"] = [c for c, x in enumerate(joints) if x["parent"] == k]
    return joints, ftime, frames


def fk(joints, frame, zero_root_translation=True):
    """1 フレームの、各ジョイントのワールドの回転と位置。joint_Root の移動は 0 にできる。"""
    rots, poss = [], []
    for k, j in enumerate(joints):
        p = list(j["offset"])
        r = I3
        if j["channels"]:
            has_pos = False
            for n, ch in enumerate(j["channels"]):
                v = frame[j["col"] + n]
                if ch.endswith("position"):
                    if not has_pos:
                        p = [0.0, 0.0, 0.0]
                        has_pos = True
                    p["XYZ".index(ch[0])] = v
                else:
                    r = mm(r, rot_axis(ch[0], v))
            if zero_root_translation and j["parent"] < 0:
                p = [0.0, 0.0, 0.0]
        if j["parent"] < 0:
            rots.append(r)
            poss.append(p)
        else:
            pr, pp = rots[j["parent"]], poss[j["parent"]]
            w = mv(pr, p)
            rots.append(mm(pr, r))
            poss.append([pp[n] + w[n] for n in range(3)])
    return rots, poss
