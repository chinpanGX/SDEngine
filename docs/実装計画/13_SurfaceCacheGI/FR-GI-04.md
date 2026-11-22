# FR-GI-04 SCGI の Resolve とライティング合成

| 項目 | 内容 |
|---|---|
| まとまり | [13 Surface Cache GI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.5）、D-GI-04、D-GI-08 の v2、D-RND-01（パス 6、8）、D-TST-04、規約から作った。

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
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.h/.cpp`（変える） | — | 間接拡散光を入力に足し、アルベドを掛けて合成する（パス 8 の入力の GI。D-RND-01） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheQuality.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheQuality`、`GetQualityPreset()` | Low / Medium / High / Custom と、§3.5 の表（最小セル、Sample Count、容量、Distance Fallback）。暫定値で進める |
| シェーダ | `SurfaceCache/Resolve.hlsl`、`ATrous.hlsl`、`Temporal.hlsl`、`Upsample.hlsl` | `CSMain` | 上のパスのコンピュート |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheQualityTests.cpp` | — | 受け入れ条件 3 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheAccuracyTests.cpp` | — | 受け入れ条件 1、2、4。`test_cornell_box` で、パストレーサの候補（FR-GI-02）と比べる。時間安定性は 60 フレームを読み戻して求める |

- シェーダの置き場所は、FR-RHI-02 の「確認したいこと」の 3 に従う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. パストレーサとの相対平均誤差 ≤ 15% | `SurfaceCacheAccuracyTests`: Resolve の出力（間接拡散光）を、パストレーサの間接拡散のみの候補と比べる | doctest の結果と、求めた値 |
| 2. 時間安定性 ≤ 2% | 同じテストで、静止カメラで 60 フレーム描き、画素ごとの標準偏差の平均（相対）を求める | 同上 |
| 3. Quality プリセットの値 | `SurfaceCacheQualityTests`: 4 つのプリセットの値を §3.5 の表と比べる | doctest の結果 |
| 4. GI だけの合成画像 ≤ 15% | 同じテストで、GI だけを有効にした合成画像（「確認したいこと」の 1）をパストレーサの候補と比べる | doctest の結果と、求めた値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

- プリセットの値と見た目は暫定値で、最後の人の確認で決める（§3.5）。

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、リファレンス・パストレーサ（FR-GI-02。比較の正解）
- Deferred 描画の骨格（FR-RND-01。パス 8）
- TAA とジッタ（FR-RND-06。モーションベクトルと再投影）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件 4 の「GI だけを有効にした画像」の作り方。** 直接光を切ったときの合成の出力か、間接拡散の項だけを出す表示かが書かれていない。（おすすめ: Deferred Lighting に「間接拡散の項だけを出す」モードを作る。GI デバッグパネル（FR-DBG-11）の GI Only も同じモードを使う）
2. **受け入れ条件 1 の比べ方の単位。** パストレーサの「間接拡散のみ」の画像は、アルベドを掛けた放射輝度。Resolve の出力は放射照度。（おすすめ: Resolve の出力にアルベド / π を掛けてから比べる。受け入れ条件 4 は合成後の画像どうしなので、そのまま比べる）
