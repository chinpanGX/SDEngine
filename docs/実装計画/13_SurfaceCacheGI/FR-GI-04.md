# FR-GI-04 SCGI の Resolve とライティング合成

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.5）、D-GI-04、D-GI-08 の v2、D-RND-01（パス 6、8）、D-TST-04、D-TST-11、D-ENG-52、規約から作った。

### 受け入れ条件（仕様書のまま）

1. パストレーサ（Cornell Box、間接拡散のみ、収束後）との相対平均誤差 ≤ 15%。
2. 静止カメラ 60 フレームで、画素ごとの標準偏差の平均（相対）≤ 2%（いずれも D-TST-04）。
3. Quality プリセットごとに、パラメータが §3.5 の表の値になることを CPU テストで確かめる。
4. ライティングへの合成は、GI だけを有効にした画像と、パストレーサの間接拡散のみの画像の相対平均誤差 ≤ 15%（D-TST-04 の SCGI の行を使う）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheResolvePass.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheResolvePass` | 画面の画素ごとに、近いパッチを補間して間接拡散光を出す（パス 6 の出力。D-RND-01） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheATrousPass.h/.cpp`、`SurfaceCacheTemporalPass.h/.cpp`、`SurfaceCacheUpsamplePass.h/.cpp` | `SurfaceCacheATrousPass`、`SurfaceCacheTemporalPass`、`SurfaceCacheUpsamplePass` | À-Trous、時間累積（モーションベクトルで再投影）、アップサンプル |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.h/.cpp`（変える） | — | 間接拡散光を入力に足し、アルベドを掛けて合成する（パス 8 の入力の GI。D-RND-01）。「間接拡散の項だけを出す」モードを足す（決めたことの 1）。GI デバッグパネル（FR-DBG-11）の GI Only も同じモードを使う |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheQuality.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheQuality`、`GetQualityPreset()` | Low / Medium / High / Custom と、§3.5 の表（最小セル、Sample Count、容量、Distance Fallback）。暫定値で進める |
| シェーダ | `Runtime/Shaders/SurfaceCache/Resolve.hlsl`、`ATrous.hlsl`、`Temporal.hlsl`、`Upsample.hlsl` | `CSMain` | 上のパスのコンピュート（置き場所は D-ENG-52） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheQualityTests.cpp` | — | 受け入れ条件 3 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheAccuracyTests.cpp` | — | 受け入れ条件 1、2、4。`test_cornell_box` で、パストレーサの候補（FR-GI-02）と比べる。時間安定性は 60 フレームを読み戻して求める（値を測る L2 なので doctest の GPU のテスト。D-TST-11）。相対平均誤差は `Core/ImageCompare`（FR-GI-02 で足したもの）で求める |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. パストレーサとの相対平均誤差 ≤ 15% | `SurfaceCacheAccuracyTests`: Resolve の出力（放射照度）にアルベド / π を掛けて放射輝度にそろえ、パストレーサの間接拡散のみの候補と比べる（決めたことの 2） | doctest の結果と、求めた値 |
| 2. 時間安定性 ≤ 2% | 同じテストで、静止カメラで 60 フレーム描き、画素ごとの標準偏差の平均（相対）を求める | 同上 |
| 3. Quality プリセットの値 | `SurfaceCacheQualityTests`: 4 つのプリセットの値を §3.5 の表と比べる | doctest の結果 |
| 4. GI だけの合成画像 ≤ 15% | 同じテストで、Deferred Lighting の「間接拡散の項だけを出す」モードの出力を、パストレーサの候補とそのまま比べる | doctest の結果と、求めた値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

- プリセットの値と見た目は暫定値で、最後の人の確認で決める（§3.5）。

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、リファレンス・パストレーサ（FR-GI-02。比較の正解）
- Deferred 描画の骨格（FR-RND-01。パス 8）
- TAA とジッタ（FR-RND-06。モーションベクトルと再投影）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 4 の「GI だけを有効にした画像」は、Deferred Lighting に作る「間接拡散の項だけを出す」モードの出力にする。GI デバッグパネル（FR-DBG-11）の GI Only も同じモードを使う。
2. 受け入れ条件 1 は、Resolve の出力（放射照度）にアルベド / π を掛けてから、パストレーサの間接拡散のみの画像（放射輝度）と比べる。受け入れ条件 4 は合成後の画像どうしなので、そのまま比べる。
