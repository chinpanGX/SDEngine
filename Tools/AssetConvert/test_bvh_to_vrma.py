"""bvh_to_vrma.py の当てはめの基準と加工（区間、伸ばし、往復、その場）のテスト。標準ライブラリだけ。

使い方: python -B -I -X utf8 -m unittest discover -s Tools/AssetConvert -p "test_bvh_to_vrma.py"
"""
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # -I ではスクリプトのフォルダが sys.path に入らない
import bvhlib as L
import tpose_fit as F
import verify_vrma as V

REPO = os.path.dirname(os.path.dirname(HERE))
TOOL = HERE
SRC = os.path.join(TOOL, "source", "dataset-1_walk_normal_002.bvh")
WALK = os.path.join(REPO, "Samples", "Demo", "Assets", "Motions", "Walk", "walk_normal_002.vrma")
ARGS = {"fit_ref": "--fit-ref", "range": "--range", "in_place": "--in-place",
        "ping_pong": "--ping-pong", "stretch": "--stretch"}
POS_TOL_M = 0.01e-3  # 0.01 mm


def convert(dst, *extra, src=SRC):
    return subprocess.run([sys.executable, "-B", "-I", "-X", "utf8",
                           os.path.join(TOOL, "bvh_to_vrma.py"), src, dst, *extra],
                          capture_output=True, text=True, encoding="utf-8")


class Vrma:
    """書き出した .vrma を verify_vrma.py と同じ読み方で読み直したもの。"""

    def __init__(self, path):
        self.g, blob = V.load_glb(path)
        self.nodes = self.g["nodes"]
        self.rot, self.trans, self.times = V.read_anim(self.g, blob)
        self.parent = {c: i for i, nd in enumerate(self.nodes) for c in nd.get("children", [])}
        hb = self.g["extensions"]["VRMC_vrm_animation"]["humanoid"]["humanBones"]
        self.node_name = {v["node"]: k for k, v in hb.items()}
        self.copyright = self.g["asset"]["copyright"]

    def positions(self, key):
        """各ノードの世界の位置（verify_vrma.main の world と同じ計算。親が先に並ぶ）。"""
        R, P = {}, {}
        for i, nd in enumerate(self.nodes):
            q = L.quat_to_mat(self.rot[i][key]) if i in self.rot else L.I3
            t = self.trans[i][key] if i in self.trans else nd.get("translation", [0, 0, 0])
            if i in self.parent:
                p = self.parent[i]
                R[i] = L.mm(R[p], q)
                w = L.mv(R[p], t)
                P[i] = [P[p][k] + w[k] for k in range(3)]
            else:
                R[i], P[i] = q, list(t)
        return P


class BvhToVrmaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.joints, _, cls.frames = L.parse_bvh(SRC)
        cls.idx = {j["name"]: k for k, j in enumerate(cls.joints) if not j["end"]}
        cls.plain = cls.run_ok("plain.vrma")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @classmethod
    def run_ok(cls, name, *extra, src=SRC):
        out = os.path.join(cls.tmp.name, name)
        r = convert(out, *extra, src=src)
        assert r.returncode == 0, r.stderr
        return out

    def max_diff_to_bvh(self, v, key_to_frame):
        """各キーの関節の位置と、BVH の対応するフレームの順運動学（joint_Root の移動を除く）の最大の差（メートル）。"""
        rev = {b: n for n, b in F.HUMAN.items()}
        worst = 0.0
        for key, f in key_to_frame:
            P = v.positions(key)
            _, bp = L.fk(self.joints, self.frames[f])
            for i, nm in v.node_name.items():
                ref = [x * 0.01 for x in bp[self.idx[rev[nm]]]]
                worst = max(worst, max(abs(P[i][k] - ref[k]) for k in range(3)))
        return worst

    def test_no_options_matches_committed_walk(self):  # (1)
        with open(self.plain, "rb") as a, open(WALK, "rb") as b:
            self.assertEqual(a.read(), b.read())

    def test_fit_ref_same_bvh_is_identical(self):  # (2) 前半
        out = self.run_ok("ref_same.vrma", ARGS["fit_ref"], SRC)
        with open(out, "rb") as a, open(self.plain, "rb") as b:
            self.assertEqual(a.read(), b.read())

    def test_fit_ref_short_bvh_uses_reference_tpose(self):  # (2) 後半
        with open(SRC, encoding="utf-8") as f:
            text = f.read()
        head, motion = text.split("MOTION", 1)
        lines = motion.strip().splitlines()
        ftime_line, rows = lines[1], lines[2:2 + 10]
        short = os.path.join(self.tmp.name, "short.bvh")
        with open(short, "w", encoding="utf-8", newline="\n") as f:
            f.write(head + "MOTION\nFrames:\t%d\n%s\n%s\n" % (len(rows), ftime_line, "\n".join(rows)))
        out = self.run_ok("short.vrma", ARGS["fit_ref"], SRC, src=short)
        a, b = Vrma(out), Vrma(self.plain)
        self.assertEqual(len(a.times), 10)
        for na, nb in zip(a.nodes, b.nodes):
            self.assertEqual(na["name"], nb["name"])
            for x, y in zip(na["translation"], nb["translation"]):
                self.assertLessEqual(abs(x - y), 1e-6, na["name"])

    def test_range_keys_match_bvh_fk(self):  # (3)
        first, last = 5, 20
        v = Vrma(self.run_ok("range.vrma", ARGS["range"], "%d:%d" % (first, last)))
        self.assertEqual(len(v.times), last - first + 1)
        self.assertEqual(v.times[0], 0.0)
        worst = self.max_diff_to_bvh(v, [(k, first + k) for k in range(len(v.times))])
        print("\n(3) 区間の関節の位置の最大の差: %.4f mm" % (worst * 1000))
        self.assertLessEqual(worst, POS_TOL_M)

    def test_in_place_horizontal_constant(self):  # (4)
        v, p = Vrma(self.run_ok("inplace.vrma", ARGS["in_place"])), Vrma(self.plain)
        hips, ref = v.trans[0], p.trans[0]
        self.assertTrue(any(abs(r[0] - ref[0][0]) > 1e-3 for r in ref), "元の腰に水平の移動が無い")
        for h, r in zip(hips, ref):
            self.assertEqual((h[0], h[2]), (ref[0][0], ref[0][2]))
            self.assertEqual(h[1], r[1])
        self.assertEqual(v.rot, p.rot)

    def test_ping_pong_mirrors(self):  # (5)
        v, p = Vrma(self.run_ok("pingpong.vrma", ARGS["ping_pong"])), Vrma(self.plain)
        n = len(p.times)
        self.assertEqual(len(v.times), 2 * n - 1)
        self.assertAlmostEqual(v.times[-1], 2 * p.times[-1], places=5)
        for i in range(2 * n - 1):
            j = 2 * n - 2 - i
            self.assertEqual(v.trans[0][i], v.trans[0][j])
            for node in v.rot:
                self.assertEqual(v.rot[node][i], v.rot[node][j])
        for i in range(n):
            self.assertEqual(v.trans[0][i], p.trans[0][i])

    def test_stretch_2x(self):  # (6)
        v, p = Vrma(self.run_ok("stretch.vrma", ARGS["stretch"], "2")), Vrma(self.plain)
        self.assertEqual(len(v.times), len(p.times))
        self.assertAlmostEqual(v.times[-1], 2 * p.times[-1], places=5)
        for a, b in zip(v.times, p.times):
            self.assertAlmostEqual(a, 2 * b, places=5)
        worst = self.max_diff_to_bvh(v, [(k, k) for k in range(len(v.times))])
        print("\n(6) 伸ばしの関節の位置の最大の差: %.4f mm" % (worst * 1000))
        self.assertLessEqual(worst, POS_TOL_M)

    def test_outputs_pass_contract_and_copyright(self):  # (7)
        cases = [
            ("c_ref.vrma", [ARGS["fit_ref"], SRC], []),
            ("c_range.vrma", [ARGS["range"], "3:12"], ["frames 3-12"]),
            ("c_inplace.vrma", [ARGS["in_place"]], ["in place"]),
            ("c_pingpong.vrma", [ARGS["ping_pong"]], ["ping-pong"]),
            ("c_stretch.vrma", [ARGS["stretch"], "1.5"], ["stretched x1.5"]),
            ("c_all.vrma", [ARGS["range"], "0:15", ARGS["stretch"], "2", ARGS["ping_pong"], ARGS["in_place"]],
             ["frames 0-15", "stretched x2", "ping-pong", "in place"]),
        ]
        for name, extra, words in cases:
            with self.subTest(name=name):
                v = Vrma(self.run_ok(name, *extra))
                V.check_contract(v.g, v.rot, v.trans)
                changes = v.copyright.split("Changes:", 1)[1]
                for w in words:
                    self.assertIn(w, changes)

    def test_invalid_range_or_factor_fails_without_output(self):  # (8)
        n = len(self.frames)
        for extra in ([ARGS["range"], "0:%d" % n], [ARGS["range"], "-1:5"], [ARGS["range"], "10:5"],
                      [ARGS["stretch"], "0"], [ARGS["stretch"], "-2"]):
            with self.subTest(args=extra):
                out = os.path.join(self.tmp.name, "bad.vrma")
                r = convert(out, *extra)
                self.assertNotEqual(r.returncode, 0)
                self.assertFalse(os.path.exists(out))


if __name__ == "__main__":
    unittest.main()
