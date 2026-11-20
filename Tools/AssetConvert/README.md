# AssetConvert

デモの資材を作るときに使った、変換と検証のスクリプト。標準ライブラリだけの Python（3.14 で確認）。

| ファイル | 役割 |
|---|---|
| `bvh_to_vrma.py` | BVH（Bandai Namco のデータセットの骨 22 本）を、VRM Animation（`.vrma`）に変換する |
| `verify_vrma.py` | 書き出した `.vrma` を、元の BVH とは別の経路で読み直して検証し、骨格の画像（PNG）を出す |
| `tpose_fit.py` | 立った姿勢での各骨の向きを、データから当てはめて、T ポーズでの向きを作る（変換の中心） |
| `bvhlib.py` | BVH の読み込み、順運動学、行列とクォータニオンの道具 |
| `source/` | 変換の元の BVH（`dataset-1_walk_normal_002.bvh`）と、その LICENSE（CC BY-NC 4.0） |

## 使い方

```bash
python -B -I -X utf8 Tools/AssetConvert/bvh_to_vrma.py Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh Assets/Motions/Walk/walk_normal_002.vrma
python -B -I -X utf8 Tools/AssetConvert/verify_vrma.py Assets/Motions/Walk/walk_normal_002.vrma Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh check.png
```

`-I` は、カレントフォルダの余計なファイルを読み込まないため。`-B` は、`__pycache__` を作らないため。

## 変換の方法

BVH のレストの姿勢（回転 0）は T ポーズではない。VRM Animation は、レストが T ポーズであることを求めるので、次のように組み直す。

1. 各骨の、立った姿勢での向きを求める。骨の軸（子の方向）が、上・下・前・横を向く、座標軸に揃った 24 通りの向きのうち、全フレームの実際の向きにいちばん近いものを選ぶ。軸まわりのねじれも、これで決まる。
2. 足とつま先だけは、足の裏が水平に着いているときの骨が斜め下を向く。足首とつま先の関節がいちばん低いフレームの傾き（`dataset-1_walk_normal_002.bvh` では足 40 度、つま先 22 度）を足す。
3. 腕は、下がった向きから Z 軸まわりに 90 度開いて T ポーズにする。
4. 各フレームの回転を「実際の世界の向き × T ポーズの向きの逆」にして、親からの相対の回転に直す。レストが無回転なので、VRM Animation の仕様書の変換式（NormalizedLocalRotation）と一致する。
5. 腰の位置は、BVH の Hips のチャンネルの値（メートル）。joint_Root の移動と回転は捨てる（その場歩き）。

## 確かめたこと（`dataset-1_walk_normal_002.bvh`、2026-11-20）

- 関節の位置が、元の BVH の姿勢と最大 0.0002 mm の差で一致する。
- 腕は下がり、ひじは前へ、ひざは後ろへ曲がる。骨格の画像で、歩行として自然に見える。
- 最後のキーが最初と同じ（ループできる）。
- 実際の VRM ビューアやエンジンでの再生は、未確認。

## 注意

- 当てはめは、`dataset-1_walk_normal_002.bvh` の 31 フレームで確かめた。ほかの BVH に使うときは、`tpose_fit.py` の当てはめの結果（骨ごとの偏差と次点との差）を見直す。
- 前に進む成分が Hips に入っている BVH（`dataset-2` や、`dataset-1` の長い歩行）は、そのままだと前へ進む。その場歩きにする加工は、このスクリプトには無い。
- 元の BVH とその LICENSE（CC BY-NC 4.0）を `source/` に置いている。非営利に限る。帰属は [Assets/Motions/Walk/NOTICE.md](../../Assets/Motions/Walk/NOTICE.md)。
