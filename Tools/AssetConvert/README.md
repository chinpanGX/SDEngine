# AssetConvert

デモの資材を作るときに使った、変換と検証のスクリプト。標準ライブラリだけの Python（3.14 で確認）。

| ファイル | 役割 |
|---|---|
| `bvh_to_vrma.py` | BVH を、VRM Animation（`.vrma`）に変換する。BVH は、Bandai Namco のデータセットの骨 22 本のもの |
| `verify_vrma.py` | 書き出した `.vrma` を、元の BVH とは別の経路で読み直して検証する。骨格の画像（PNG）を出す |
| `tpose_fit.py` | 立った姿勢での各骨の向きを、データから当てはめる。そして、T ポーズでの向きを作る（変換の中心） |
| `bvhlib.py` | BVH の読み込み、順運動学、行列とクォータニオンの道具 |
| `test_bvh_to_vrma.py` | `bvh_to_vrma.py` の当てはめの基準と加工のテスト（`unittest`。`Tests/RunTests.bat` の L1 で実行する） |
| `source/` | 変換の元の BVH（`dataset-1_walk_normal_002.bvh`）と、その LICENSE（CC BY-NC 4.0） |

## 使い方

```bash
python -B -I -X utf8 Tools/AssetConvert/bvh_to_vrma.py Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh Samples/Demo/Assets/Motions/Walk/walk_normal_002.vrma
python -B -I -X utf8 Tools/AssetConvert/verify_vrma.py Samples/Demo/Assets/Motions/Walk/walk_normal_002.vrma Tools/AssetConvert/source/dataset-1_walk_normal_002.bvh check.png
```

加工の引数は、次のとおり。組み合わせたときは、区間、伸ばし、往復、その場の順にかける。

| 引数 | 内容 |
|---|---|
| `--fit-ref <BVH>` | T ポーズの当てはめに使う BVH。骨の名前と親子が入力と同じであること。ノードの移動は入力の骨の長さで作る |
| `--range <最初>:<最後>` | 書き出すフレームの区間。0 から数える。両端を含む（`140:170` は 31 フレーム）。最初のキーの時間は 0 秒。基準を渡さなければ、区間のフレームだけで当てはめる |
| `--stretch <倍率>` | キーの時間を倍率倍にする（キーの数は変えない）。0 より大きい値 |
| `--ping-pong` | N 個のキーの後ろに、N-2 番から 0 番までを逆順に足す（2N-1 個、長さ 2 倍） |
| `--in-place` | 腰の位置の水平成分（X と Z）を最初のキーの値に留める。上下の動きと腰の向きは残す |

```bash
python -B -I -X utf8 Tools/AssetConvert/bvh_to_vrma.py long.bvh idle.vrma --range 140:170 --fit-ref long.bvh --ping-pong --in-place
python -B -I -X utf8 -m unittest discover -s Tools/AssetConvert -p "test_bvh_to_vrma.py"
```

区間が BVH のフレームの範囲の外のとき、倍率が 0 以下のとき、基準と入力の骨格が違うときは、終了コード 2 で終わる。このときは、ファイルを書かない。加工したときは、`asset.copyright` の変更の記述（`Changes:`）の後ろに、行った加工を `Further changes:` として書く。これは、CC BY-NC 4.0 の、変更を示す条件にあたる。

`-I` は、カレントフォルダの余計なファイルを読み込まないため。`-B` は、`__pycache__` を作らないため。

## 変換の方法

BVH のレストの姿勢（回転 0）は T ポーズではない。VRM Animation は、レストが T ポーズであることを求める。そのため、次のように組み直す。

1. 各骨の、立った姿勢での向きを求める。骨の向きの候補は、座標軸に揃った 24 通りの向き。候補の向きでは、骨の軸（子の方向）が、上・下・前・横を向く。候補のうち、全フレームの実際の向きにいちばん近いものを選ぶ。軸まわりのねじれも、この選び方で決まる。
2. 足とつま先だけは、足の裏が水平に着いているときの骨が斜め下を向く。足首とつま先の関節がいちばん低いフレームの傾き（`dataset-1_walk_normal_002.bvh` では足 40 度、つま先 22 度）を足す。
3. 腕は、下がった向きから Z 軸まわりに 90 度開いて T ポーズにする。
4. 各フレームの回転を、「実際の世界の向き × T ポーズの向きの逆」にする。その回転を、親からの相対の回転に直す。レストは無回転。そのため、この変換は、VRM Animation の仕様書の変換式（NormalizedLocalRotation）と一致する。
5. 腰の位置は、BVH の Hips のチャンネルの値（メートル）。joint_Root の移動と回転は捨てる（その場歩き）。

## 確かめたこと（`dataset-1_walk_normal_002.bvh`、2026-11-20）

- 関節の位置が、元の BVH の姿勢と最大 0.0002 mm の差で一致する。
- 腕は下がる。ひじは前へ、ひざは後ろへ曲がる。骨格の画像で、歩行として自然に見える。
- 最後のキーが最初と同じ（ループできる）。
- 実際の VRM ビューアやエンジンでの再生は、未確認。

## 注意

- 当てはめは、`dataset-1_walk_normal_002.bvh` の 31 フレームで確かめた。ほかの BVH に使うときは、`tpose_fit.py` の当てはめの結果（骨ごとの偏差と次点との差）を見直す。
- 前に進む成分が Hips に入っている BVH（`dataset-2` や、`dataset-1` の長い歩行）は、そのままだと前へ進む。その場歩きにするには `--in-place` を渡す。
- 短い区間（数十フレーム）だけで当てはめると、動きの少ない骨の向きを取り違えることがある（例: 上腕のねじれ）。`--range` で切るときは、`--fit-ref` に元の長い BVH を渡す。
- 元の BVH とその LICENSE（CC BY-NC 4.0）を `source/` に置いている。非営利に限る。帰属は [Samples/Demo/Assets/Motions/Walk/NOTICE.md](../../Samples/Demo/Assets/Motions/Walk/NOTICE.md)。
