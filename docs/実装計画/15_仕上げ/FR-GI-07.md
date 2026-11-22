# FR-GI-07 GI の Async Compute 実行

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-GI-08 の v3、D-RG-07、D-ENG-04、U-03、U-09、規約から作った。SER の部分は、任意の「SER によるトレースの並べ替え」（FR-GI-07-SER）に分けてある。

### 受け入れ条件（仕様書のまま）

01 の「PIX で前後を記録する」は、自前の計測での判定に替える（U-03-3）。Async Compute へのパス振り分け（FR-RG-08。[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md)）と同じテストで判定する（画像の一致、キューが Compute、2 つのキューの区間の重なり、フレーム時間の暫定値）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/*.h/.cpp`（FR-GI-03、04 で作ったもの。変える） | — | キャッシュの更新の 4 つのパス（Allocate、Schedule、Trace、Evict）を `AsyncCompute` で登録する（FR-RG-08 の `PassQueue`。FR-RG-08 の決めたことの 2）。Resolve 以降はグラフィックスのキューに残す。グラフィックスのキューで書いたリソースを読むときの待ち合わせは、RenderGraph に任せる |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp`（変える） | — | 全部をグラフィックスに置く版でも同じ結果になるよう、パスの間の依存を宣言で表す（暗黙の順番に頼らない） |
| テスト | `Tests/Runtime.Tests/RenderGraph/AsyncComputeTests.cpp`（FR-RG-08 で作ったもの） | — | 同じテストで判定する |

- FR-RG-08 で SCGI の振り分けまで済むので、FR-RG-08 と同じテストの結果で、両方の状態を同時に「検証済み」にする。まとまりの表の補足の欄に、FR-RG-08 と同じテストで判定したことを書く（決めたことの 1）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 画像の一致 | FR-RG-08 の (a)（Async 版と同期版の画像の差が画像テストの行の範囲内） | `Build/test-results.txt` の行 |
| キューが Compute | FR-RG-08 の (b)。SCGI のキャッシュの更新の 4 つのパスのキューが Compute | doctest の結果 |
| 2 つのキューの区間の重なり | FR-RG-08 の暫定の方法（`GetClockCalibration`。できなければ外して記録） | doctest の結果と記録 |
| フレーム時間の暫定値 | FR-RG-08 と同じ（同期版の 105% 以下。値を記録） | 記録した値 |

### 先に要るもの

- Async Compute へのパス振り分け（FR-RG-08）
- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. FR-RG-08 を作り終えた時点でこの要件の中身も済むので、FR-RG-08 と同じテストの結果で、両方の状態を同時に「検証済み」にする。補足の欄に、同じテストで判定したことを書く。
