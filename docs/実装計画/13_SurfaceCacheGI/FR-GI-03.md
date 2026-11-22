# FR-GI-03 SCGI のキャッシュ本体

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-GI-01〜06、D-GI-08 の v1、D-RG-05、D-RND-06、D-TST-04、D-TST-11、D-ENG-52、規約から作った。

### 受け入れ条件（仕様書のまま）

1. CPU テスト: キーとハッシュ（D-GI-06 の共通ヘッダを C++ でコンパイルして確かめる）。
2. 読み戻しテスト: Cornell Box で、赤い壁の近くの床パッチの R/G ≥ 1.2（D-TST-04）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| シェーダ（C++ と共有） | `Runtime/Shaders/SurfaceCache/SurfaceCacheKey.hlsli` | `MakePatchKey()`、`HashPatchKey()` など | 64bit キー（クリップマップの段、セル、法線方向 8 方向）とハッシュ関数。`.hlsli` と C++ の両方でコンパイルできるように書く（D-GI-06）。64bit アトミックが無い GPU のための 32bit キー 2 本の形も持つ（D-GI-02） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheTypes.h` | `SDEngine::RenderPipeline::PatchEntry` | 40 bytes のパッチ（D-GI-02）。`static_assert` で大きさを確かめる |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCache.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCache` | ハッシュ表（オープンアドレス法、容量 2^18〜2^20）とパッチのバッファ、カメラに追従するクリップマップ（例: Size 64 m、4 段、セル 0.25 / 0.5 / 1 / 2 m。D-GI-03） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheGIFeature` | RenderFeature。ON / OFF だけで設定を持たない（D-GI-05）。Render Pipeline Asset の Renderer Features に並ぶ（25_Inspector の S-10）。パスを RenderGraph に足す（D-RG-05） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheGlobalIllumination` | Volume のオーバーライド（VolumeComponent）。この要件では State、Size、Sample Count、Temporal Smoothing、Distance Fallback の 5 項目を持つ。残りの 4 項目は FR-GI-05 で足す（決めたことの 1） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/*.h/.cpp` | `SurfaceCacheAllocatePass`、`SurfaceCacheSchedulePass`、`SurfaceCacheTracePass`、`SurfaceCacheEvictPass` | RenderGraph のパス（compute）。Allocate → Schedule → Trace → Evict（D-GI-04）。Trace は `RayQuery`（D-GI-01）で、当たった先のパッチを読んで無限バウンスにする。キャッシュの外は Distance Fallback で SH9（D-RND-06）を使う。推定は E ≈ π × ΣL / N、蓄積は α = max(1 / (n + 1), 1 − TemporalSmoothing) の EMA |
| シェーダ | `Runtime/Shaders/SurfaceCache/Allocate.hlsl`、`Schedule.hlsl`、`Trace.hlsl`、`Evict.hlsl` | `CSMain` | 上の 4 つのパスのコンピュート |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheKeyTests.cpp` | — | 受け入れ条件 1。共通ヘッダを C++ で include して、キーの往復、近いセルや別の法線で衝突しないこと、ハッシュの分布を確かめる |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheReadbackTests.cpp` | — | 受け入れ条件 2。`test_cornell_box` を数十フレーム回し、パッチのバッファを読み戻して、赤い壁の近くの床パッチの R/G を求める（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |

- シェーダは `Runtime/Shaders/` に置く（D-ENG-52）。共通ヘッダは C++ からも include するので、RenderPipeline とテストのプロジェクトのインクルードパスに `Runtime/Shaders/` を通す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. キーとハッシュの CPU テスト | `SurfaceCacheKeyTests` | doctest の結果（`Build/test-log.txt`） |
| 2. 赤い壁の近くの床パッチの R/G ≥ 1.2 | `SurfaceCacheReadbackTests`（GPU で回して読み戻す）。「近く」は、赤い壁から 1 セル（最小セルの大きさ）以内にある、上向きの法線方向の床パッチとし、その平均の R/G を求める。範囲はテストの中に定数で書き、結果に記録する | doctest の結果と、求めた R/G の値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`、GPU-Based Validation | `Build/test-log.txt` |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01）、リファレンス・パストレーサ（FR-GI-02。先に正解を作る。D-GI-07）
- Volume のコア（FR-VOL-01）
- 大気散乱の空と環境光（FR-RND-05。SH9 を Distance Fallback に使う）
- Deferred 描画の骨格（FR-RND-01。GBuffer）
- Render Pipeline Asset の Inspector（FR-INS-09。Renderer Features の一覧）
- テストシーンの一覧（FR-TST-04。`test_cornell_box`）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. オーバーライドは、この要件で State、Size、Sample Count、Temporal Smoothing、Distance Fallback の 5 項目で作り、残りを「SCGI オーバーライドの項目」（FR-GI-05）で足して 9 項目にそろえる。
2. 受け入れ条件 2 の「赤い壁の近くの床パッチ」は、赤い壁から 1 セル（最小セルの大きさ）以内にある、上向きの法線方向の床パッチの平均の R/G とする。範囲をテストの中に定数で書き、結果に記録する。
