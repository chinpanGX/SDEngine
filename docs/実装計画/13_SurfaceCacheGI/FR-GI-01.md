# FR-GI-01 DXR 基盤とレイクエリ影

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-ENG-04、D-ENV-01、D-GI-01、D-ENG-52、D-TST-09、D-ENG-59、D-TST-11、[40_検証](../../仕様書/品質/40_検証.md) §3.7、[cpp-runtime](../../rules/cpp-runtime.md)、規約から作った。

### 受け入れ条件（仕様書のまま）

1. 遮蔽物が既知のシーンで、RT の影のマスクと、CPU の総当たりのレイキャストの結果の不一致の画素が 0.1% 以下（同じ幾何を厳密に解くので値を絞れる。D-TST-04 に行を足す）。
2. 01 の「RT の影とシャドウマップの影の差が許容値内」は、暫定値（案）「マスクの不一致が 1% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。シャドウマップの解像度とバイアスで変わる）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/RaytracingSupport.h/.cpp` | `SDEngine::RenderHardwareInterface::GetRaytracingTier()` | `CheckFeatureSupport` で DXR Tier 1.1 を確かめ、起動ログに書く（NFR-01。[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13） |
| RenderHardwareInterface | `RenderHardwareInterface/AccelerationStructure.h/.cpp` | `SDEngine::RenderHardwareInterface::BottomLevelAS`、`TopLevelAS` | BLAS と TLAS のバッファ（D3D12MA）、スクラッチ、構築と更新（`ALLOW_UPDATE`）。`d3d12.h` は RenderHardwareInterface の内側に閉じ込める |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `BuildAccelerationStructure()` など | 構築と更新のコマンド、UAV バリア |
| RenderPipeline | `RenderPipeline/RaytracingScene.h/.cpp` | `SDEngine::RenderPipeline::RaytracingScene` | 描画データ（FR-ECS-04）のメッシュごとに BLAS を持ち、毎フレーム TLAS を作り直す。インスタンスごとに、ジオメトリとマテリアルの bindless の番号を表にして渡す |
| RenderPipeline | `RenderPipeline/Passes/RayTracedShadowPass.h/.cpp` | `SDEngine::RenderPipeline::RayTracedShadowPass` | RenderGraph のパス（compute）。深度から位置を戻し、Directional Light へ `RayQuery` を飛ばして影のマスクを書く。マスクは検証と SCGI のトレースの土台に使い、Deferred Lighting の影は CSM（D-RND-05）のままにする（決めたことの 1） |
| シェーダ | `Runtime/Shaders/Raytracing/RaytracingCommon.hlsli` | — | TLAS、インスタンスの表、bindless のジオメトリとマテリアルの読み方（置き場所は D-ENG-52） |
| シェーダ | `Runtime/Shaders/Raytracing/RayTracedShadow.hlsl` | `CSMain` | 影のマスクのコンピュート |
| テスト | `Tests/Runtime.Tests/Common/ReferenceRaycaster.h/.cpp` | `SDEngine::Tests::ComputeShadowMask()` | CPU の総当たりのレイキャスト（全三角形と交差を調べる）。受け入れ条件 1 の比較先 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/RayTracedShadowTests.cpp` | — | 受け入れ条件 1、2 |
| テスト | `Tests/Scenes/test_rt_shadow.scene`（D-TST-09、D-ENG-59） | — | 地面の平面の上に、箱と球を 1 つずつ置き、Directional Light を斜めから当てる。テストシーンの一覧（FR-TST-04）に足す |

- [40_検証](../../仕様書/品質/40_検証.md) §3.7 の許容値の表（`Tests/tolerances.json`）に、受け入れ条件 1 の行を足す（仕様書の指示。変更履歴にも書く）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. CPU のレイキャストとの不一致 ≤ 0.1% | `RayTracedShadowTests`: `test_rt_shadow` で影のマスクを読み戻し、`ReferenceRaycaster` の結果と画素ごとに比べる（値を測る L2 なので doctest の GPU のテスト。D-TST-11） | doctest の結果（`Build/test-log.txt`） |
| 2. シャドウマップとの不一致 ≤ 1%（暫定） | 同じテストで、CSM（FR-RND-04）の影のマスクと比べ、不一致の割合を記録する | doctest の結果と、記録した値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`、GPU-Based Validation を有効にして描く（[40_検証](../../仕様書/品質/40_検証.md) の L2） | `Build/test-log.txt` |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release。TLAS の作り直しを含む） | `Build/test-results.txt` |

### 先に要るもの

- bindless とテクスチャ読み込み（FR-RHI-04）、glTF メッシュの簡易描画（FR-RHI-06）、フレームリソースとメモリ確保（FR-RHI-03）
- Render Graph のパス登録（FR-RG-01）、実行順とバリアの自動決定（FR-RG-02）
- Deferred 描画の骨格（FR-RND-01）、影（CSM・シャドウアトラス）（FR-RND-04。受け入れ条件 2 の比較相手）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. RT の影のマスクは、検証と SCGI のトレースの土台として作る。Deferred Lighting の影は CSM（D-RND-05）のままにする。
2. 遮蔽物が既知のテストシーンは `test_rt_shadow`（`Tests/Scenes/test_rt_shadow.scene`）。地面の平面の上に箱と球を 1 つずつ置き、Directional Light を斜めから当てる。FR-TST-04 の「機能を足すたびにテストシーンを足す」に従う。
