# FR-GI-01 DXR 基盤とレイクエリ影

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.1、§5）、D-ENG-04（DXR 1.1 のインライン `RayQuery`）、D-ENV-01（DXR Tier 1.1）、D-GI-01、D-RND-05（Deferred Lighting の影は CSM のまま）、D-ENG-52、D-TST-09、D-ENG-59、D-TST-11、D-PH-15（RT の影の使い道）、[40_検証](../../仕様書/品質/40_検証.md) §3.7、§3.8 の `test_rt_shadow`、[cpp-runtime](../../rules/cpp-runtime.md)、[coding-style](../../rules/coding-style.md) から作った。GPU のテストの道具（`GpuTestContext`、`RunComputeAndReadBack`）は「固定露出と暫定トーンマップ」（FR-RND-02）、比べる CSM は「影（CSM・シャドウアトラス）」（FR-RND-04）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

1. 遮蔽物が既知のシーンで、RT の影のマスクと、CPU の総当たりのレイキャストの結果の不一致の画素が 0.1% 以下（同じ幾何を厳密に解くので値を絞れる。D-TST-04 に行を足す）。
2. 01 の「RT の影とシャドウマップの影の差が許容値内」は、暫定値（案）「マスクの不一致が 1% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。シャドウマップの解像度とバイアスで変わる）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/RenderFeature.h`（ある。足す）、`RenderPipeline/DeferredRenderer.cpp`（足す） | `RenderFeatureEntry` にライティングの前の段の関数（例: `add_pre_lighting_passes`。無い Feature は `nullptr`） | 土台 1（D-PH-64。新しい ID は作らず、この要件の最初の手順で作る。D-PH-17）。いまの `add_passes` は Deferred Lighting のあとにだけ呼ばれる（RenderFeature.h のコメント）。GBuffer のあと、`AddDeferredLightingPass` の前に、前の段の関数を名前の順で呼ぶ。使うのは SCGI の Allocate〜Trace（FR-GI-03）と、ライティングへの寄与（FR-GI-04） |
| RenderPipeline | `RenderPipeline/RenderFeature.h`、`RenderPipeline/DeferredRenderer.h/.cpp`（足す） | Feature のフレームをまたぐ状態の置き場 | 土台 2（D-PH-64）。いまの `RenderFeatureEntry` は関数のポインタだけで、状態を持てない。Feature ごとの状態（GPU のバッファ、時間累積の履歴）を `DeferredRenderer` が持ち、前の段とあとの段の関数に渡す。外から状態を引く関数（例: `ResetCache()` の呼び先）も、ここから引く。使うのは FR-GI-03、FR-GI-05、FR-LGT-02 の `ResetCache`、FR-DBG-11 |
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp`、`RenderGraph/RenderGraphResources.h`（足す） | `BufferHandle`、`ImportBuffer()`、`RenderGraphBuilder` のバッファの Read と Write、`RenderGraphContext::GetBuffer()` | 土台 3（D-PH-64）。いまの RenderGraph はテクスチャだけを扱う（`ImportTexture` はあるが、バッファのハンドルは無い）。外で持つバッファを取り込み、パスの読み書きからバッファのバリア（UAV と、SRV との行き来）を決める。使うのは この要件の TLAS とインスタンスの表、FR-GI-03、FR-GI-04 |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す）、`Runtime/Shaders/DeferredLighting.hlsl`（足す） | ルート定数の空け方 | 土台 4（D-PH-64）。いまはルート定数 24 個（`RootSignature::CONSTANT_COUNT`）のうち 23 個を使い、空きは 1 つだけ。値（例: 強さ、オフセット、Ambient Occlusion の強さ）を 1 つの定数バッファにまとめ、ルート定数にはその番号だけを置くなどして空ける（どう空けるかは実装で決め、報告する）。使うのは GI の入力（FR-GI-04）と、Intensity（FR-GI-05） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/RenderFeatureStageTests.cpp`、`Tests/Runtime.Tests/RenderGraph/RenderGraphBufferTests.cpp` | — | 土台ごとに確認を 1 つずつ置く。1: 前の段の関数が Deferred Lighting のパスより前に登録される。2: 2 フレーム続けて描いても、Feature の状態が同じものとして渡る。3: 取り込んだバッファを Write、Read の順に使う 2 つのパスのあいだに UAV のバリアが入る。4: Deferred Lighting の画像が、ルート定数を空ける前の候補画像と変わらない（既存の画像テストの候補のまま PASS） |
| RenderHardwareInterface | 「動作環境（Windows 11・DXR Tier 1.1）」（NFR-01）で作ったもの（使う。作らない。D-PH-65） | `GetRaytracingTier()`、`RaytracingTier`（名前と置き場所は NFR-01 の作業の計画に従う） | `CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5)` で DXR の Tier を返し、`--print-environment` の `RaytracingTier` に出る。この要件は、起動ログに出すことだけを足す（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13）。Tier 1.1 未満のときの扱いは決めたこと 3 |
| RenderHardwareInterface | `RenderHardwareInterface/AccelerationStructure.h/.cpp` | `SDEngine::RenderHardwareInterface::BottomLevelAS`、`TopLevelAS`、`BlasDesc`、`TlasInstance` | BLAS と TLAS のバッファ（D3D12MA。`RAYTRACING_ACCELERATION_STRUCTURE` の状態）、スクラッチ、構築と更新（`ALLOW_UPDATE`、`PERFORM_UPDATE`）。`GetRaytracingAccelerationStructurePrebuildInfo` で大きさを求める。TLAS のインスタンスの配列とスクラッチは、最大数で確保して使い回す（NFR-11）。`d3d12.h` は RenderHardwareInterface の内側に閉じ込める（cpp-runtime） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `BuildBottomLevelAS()`、`BuildTopLevelAS()` | 構築と更新のコマンド。DXR の構築は、すでにある `list7`（`ID3D12GraphicsCommandList7`。CommandList.h:157）から呼ぶ。構築の後の UAV バリアは、すでにある `UavBarrier(Buffer&)`（CommandList.h:123）を使う（新しく作らない） |
| RenderHardwareInterface | `RenderHardwareInterface/DescriptorHeap.cpp`（足す） | TLAS の SRV | bindless のヒープ（FR-RHI-04）に TLAS の SRV（`RAYTRACING_ACCELERATION_STRUCTURE`）を置く |
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/Raytracing/RaytracingInstance.h` | `RaytracingInstanceData` | インスタンスごとの表の 1 行（頂点、インデックスの bindless の番号、頂点の並び、マテリアルの番号、オブジェクトからワールドへの行列の 3 × 4）。C++ と HLSL の両方でコンパイルできるように書く（決めたこと 4。D-GI-06 と同じ書き方） |
| RenderPipeline | `RenderPipeline/RaytracingScene.h/.cpp` | `SDEngine::RenderPipeline::RaytracingScene` | 描画データ（`RenderScene`。FR-ECS-04）のメッシュごとに BLAS を 1 つ持つ（メッシュのアセットが読まれたときに 1 回構築）。毎フレーム TLAS を作り直し、`RaytracingInstanceData` の表（構造化バッファ）を書く。インスタンスの番号（`InstanceID`）は表の行の番号。透明物（Transparent）は入れない（D-GI-10 と同じく GI の対象外） |
| RenderPipeline | `RenderPipeline/Passes/RayTracedShadowPass.h/.cpp` | `SDEngine::RenderPipeline::RayTracedShadowPass` | RenderGraph のパス（compute）。深度から位置を戻し、Directional Light へ `RayQuery`（`RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH`）を飛ばして影のマスク（`R8_UNORM`。1 = 光が届く）を書く。マスクは検証と SCGI のトレースの土台に使い、Deferred Lighting の影は CSM（D-RND-05）のままにする（決めたこと 1）。レイの始点のずらし方は決めたこと 5 |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（足す） | — | `RaytracingScene` の更新を GBuffer の前に、`RayTracedShadowPass` を GBuffer のあとに登録する。マスクを読むパスが無いフレームは、RenderGraph の未使用のパスの省略（FR-RG-02）で落ちる |
| シェーダ | `Runtime/Shaders/Raytracing/RaytracingCommon.hlsli` | `TraceShadowRay()`、`LoadInstance()`、`LoadTriangle()` | TLAS、インスタンスの表、bindless のジオメトリとマテリアルの読み方。SCGI（FR-GI-03）とパストレーサ（FR-GI-02）も使う（置き場所は D-ENG-52） |
| シェーダ | `Runtime/Shaders/Raytracing/RayTracedShadow.hlsl` | `CSMain` | 影のマスクのコンピュート（8 × 8 のスレッドグループ） |
| テスト | `Tests/Runtime.Tests/Common/ReferenceRaycaster.h/.cpp` | `SDEngine::Tests::ReferenceRaycaster`、`ComputeShadowMask()` | CPU の総当たりのレイキャスト（全三角形と Möller–Trumbore で交差を調べる。double で計算）。受け入れ条件 1 の比較先。スキニングしたメッシュ（FR-GI-06）にも使う |
| テスト | `Tests/Runtime.Tests/Common/TestSceneLoader.h/.cpp` | `SDEngine::Tests::LoadTestScene()`（まだ無い。作る） | `Tests/Scenes/<名前>.scene` を読み、`RenderScene` を返す。中身は、すでにある `TestSponzaSceneTests.cpp`（170〜190 行目）の手順を関数にしたもの: `AssetRegistry::Scan` と `ModelLibrary` を用意して `GetRenderExtractContext().models` に渡す、`Scn::LoadSceneYaml(scene, Tests::ReadAllBytes(path))`、`Scn::UpdateTransforms`、`RenderExtractSystem` を `Scn::SystemContext context{scene, {}}` で 1 回 `Update` し、`extract.scene` を返す。`--asset-root Tests/Data` と同じ走査先を足す（FR-RND-01 の決めたこと 7）。この要件から後の GPU のテストが使う |
| テスト | `Tests/Runtime.Tests/RenderHardwareInterface/AccelerationStructureTests.cpp` | — | 三角形 1 つの BLAS と TLAS を作り、`RayQuery` のコンピュートで当たり外れを読み戻す（構築の最小の確認） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/RayTracedShadowTests.cpp` | — | 受け入れ条件 1、2（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_rt_shadow.scene`（D-TST-09、D-ENG-59） | — | 地面の平面の上に、箱と球を 1 つずつ置き、Directional Light を斜めから当てる（決めたこと 2）。値は決めたこと 6 |
| テストの実行 | `Tests/RunTests.bat`（NFR-01 で作ったもの。使う。D-PH-65） | — | RT のテストの段は NFR-01 が作る。この要件の RT のテストは、`RequiresRaytracing` のスイートに入れ、名前に `[rt]` を付ければ、その段で回る。段の形（確かめるだけ）: L1 の `--test-suite-exclude`（いまは `RequiresSponza,RequiresPix,RequiresHdrOutput`）に `RequiresRaytracing` を足し、HDR の段（`--test-suite=RequiresHdrOutput` と `HDR-SKIP:`）と同じ形で、`--test-suite=RequiresRaytracing` を別に回す。`RT-SKIP:` で始まる行があれば `[SKIP]` にして `L1_SKIP` に数える。ASCII だけで書き、改行は CRLF（[batch-files](../../rules/batch-files.md)） |

- `Tests/tolerances.json` に、受け入れ条件 1 の行（`rt_shadow_vs_cpu`、0.001）と、受け入れ条件 2 の暫定の行（`rt_shadow_vs_shadow_map`、0.01）を足す（テストのファイルなので実装者が足す。FR-TST-05 のハッシュのテストを通す）。[40_検証](../../仕様書/品質/40_検証.md) §3.7 の許容値の表の行と §3.9 の変更履歴は、実装者は書き換えず、足す行を報告する。進める役が `main` で書き換える（D-PH-62）。
- `--asset-root` の走査先と `LoadTestScene()` は、FR-RND-01 の決めたこと 7 の仕組みをそのまま使う。

### 手順

1. 13 に入る前に、N1X（開発機の GPU。D-ENV-13）が DXR 1.1（`D3D12_RAYTRACING_TIER_1_1`。RayQuery）に対応しているかを、`Runtime.exe --print-environment` の `RaytracingTier` で確かめる（D-PH-66）。結果は [開発環境の導入記録](../../notes/開発環境の導入記録.md) に書く。1.1 未満なら 13 に入らず、利用者に報告する（下の手順に進まない）。
2. 13 の土台（D-PH-64）を作る。表の土台 1〜4（ライティングの前の段、Feature の状態の置き場、RenderGraph のバッファのハンドル、ルート定数の空け方）を、それぞれの確認のテストと一緒に作る。土台 4 は、Deferred Lighting を使う既存のテストと画像テストの候補が変わらないことを確かめる。
3. NFR-01 の `GetRaytracingTier()` の値を起動ログに出す。`RayQuery`（`-T cs_6_5` 以上）のシェーダがコンパイルできることを確かめる。RT のテストの段（表の「テストの実行」。NFR-01 で作ったもの）で、`RequiresRaytracing` のスイートが回ることを確かめる（SKIP は合格に数えない。決めたこと 7）。
4. `BottomLevelAS`、`TopLevelAS` と構築のコマンドを作る。`AccelerationStructureTests` を先に書く（下の 1）。
5. `ReferenceRaycaster` を作り、CPU だけのテスト（下の 2）を通す。
6. `RaytracingInstanceData`、`RaytracingScene`、`RaytracingCommon.hlsli` を作る。TLAS とインスタンスの表は、土台 3 の `ImportBuffer()` で RenderGraph に取り込む。
7. `RayTracedShadowPass` と `RayTracedShadow.hlsl` を作り、`DeferredRenderer` に登録する。
8. `test_rt_shadow.scene` と `TestSceneLoader` を作り、テストシーンの一覧（FR-TST-04）に足す。
9. `RayTracedShadowTests`（下の 3、4）を通し、受け入れ条件 2 の値を記録する。
10. NFR-11 の `--count-allocations`（D-PH-65。先に要るもの）で、毎フレームのヒープ確保が 0 であることを確かめる（TLAS の作り直しを含む）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderHardwareInterface/AccelerationStructureTests.cpp
TEST_SUITE("RequiresRaytracing")
{
TEST_CASE("[rt] a ray query hits a single triangle BLAS through the TLAS")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    // [rt] のテスト。L1 の段からは除き、RT の段で回す。Tier 1.1 未満では "RT-SKIP:" の行を出して抜け、
    // RunTests.bat が理由付きの [SKIP] にする（D-GI-13、NFR-01）
    // z = 0 の三角形 1 つの BLAS と、単位行列の TLAS を作る。
    // 三角形の内側を通るレイ 2 本と、外側を通るレイ 2 本を RayQuery で飛ばし、当たり外れと t を読み戻す
    const auto hits = TraceRaysAgainstSingleTriangle(gpu);
    CHECK(hits == std::vector<bool>{true, true, false, false});
    CHECK(gpu.GetDebugMessageCount() == 0);
}
}

// Tests/Runtime.Tests/RenderPipeline/RayTracedShadowTests.cpp（CPU だけ。GPU を使わない。RequiresRaytracing に入れない）
TEST_CASE("the reference raycaster finds the occluder of a known box")
{
    // 平面の上 1 m に 1 m の箱。真上からの光で、箱の真下の点は影、箱から 2 m 離れた点は光が届く
}

// Tests/Runtime.Tests/RenderPipeline/RayTracedShadowTests.cpp
// 下の 2 つも [rt] の GPU のテストなので、TEST_SUITE("RequiresRaytracing") に入れ、名前に [rt] を付ける
TEST_CASE("[rt] ray traced shadow mask matches the brute-force CPU raycast within 0.1%")  // 受け入れ条件 1
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = LoadTestScene("test_rt_shadow");
    const ShadowMaskImage gpu_mask = RenderRayTracedShadowMask(gpu, scene, 512, 512);  // 深度と一緒に読み戻す
    const ShadowMaskImage cpu_mask = ReferenceRaycaster(scene).ComputeShadowMask(gpu_mask.world_positions, scene.sun_direction);
    const float mismatch = CountMismatchedPixels(gpu_mask, cpu_mask) / static_cast<float>(gpu_mask.CountGeometryPixels());
    LogInfo("rt shadow vs cpu mismatch: {:.5f}", mismatch);
    CHECK(mismatch <= GetTolerance("rt_shadow_vs_cpu"));  // 0.001
    CHECK(gpu.GetDebugMessageCount() == 0);
}

TEST_CASE("[rt] ray traced shadow mask and the cascaded shadow map differ by at most 1% (provisional)")  // 受け入れ条件 2
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = LoadTestScene("test_rt_shadow");
    const ShadowMaskImage rt_mask = RenderRayTracedShadowMask(gpu, scene, 512, 512);
    const ShadowMaskImage csm_mask = RenderCascadedShadowMask(gpu, scene, 512, 512);  // FR-RND-04 の Shadows.hlsli を 0 / 1 に切る
    const float mismatch = CountMismatchedPixels(rt_mask, csm_mask) / static_cast<float>(rt_mask.CountGeometryPixels());
    LogInfo("rt shadow vs csm mismatch: {:.5f}", mismatch);  // 測った値を記録する（実装で確定すること）
    CHECK(mismatch <= GetTolerance("rt_shadow_vs_shadow_map"));  // 0.01（暫定）
}
```

- `RenderCascadedShadowMask` は、PCF の 5 × 5 の結果を 0.5 で切って 0 / 1 にする（RT の影は 0 / 1 なので、半影の画素を数えないよう、どちらの値に近いかで比べる）。
- 不一致を数える画素は、空（深度が遠方面）を除いた幾何のある画素だけにする（`CountGeometryPixels`）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. CPU のレイキャストとの不一致 ≤ 0.1% | `RayTracedShadowTests`: `test_rt_shadow` で影のマスクを読み戻し、`ReferenceRaycaster` の結果と画素ごとに比べる（値を測る L2 なので doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の不一致の割合 |
| 2. シャドウマップとの不一致 ≤ 1%（暫定） | 同じテストで、CSM（FR-RND-04）の影のマスクと比べ、不一致の割合を記録する | doctest の結果と、記録した値（[実装で確定すること](../../仕様書/実装で確定すること.md) の行） |
| （補助）BLAS と TLAS の構築 | `AccelerationStructureTests`（L2 の GPU のテスト） | `Build/test-results.txt` の該当行 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`、GPU-Based Validation を有効にして描く（[40_検証](../../仕様書/品質/40_検証.md) の L2） | `Build/test-log.txt` |
| （D-TST-12）前のテストシーンの候補画像 | Deferred Lighting の影は CSM のままなので、前のテストシーンの候補は変わらない（扱い (1)） | `Build/test-results.txt` の L2 の行が候補のまま PASS |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release。TLAS の作り直しを含む） | `Build/test-results.txt` |

### 先に要るもの

- bindless とテクスチャ読み込み（FR-RHI-04）、glTF メッシュの簡易描画（FR-RHI-06）、フレームリソースとメモリ確保（FR-RHI-03）
- Render Graph のパス登録（FR-RG-01）、実行順とバリアの自動決定（FR-RG-02）
- Deferred 描画の骨格（FR-RND-01）、影（CSM・シャドウアトラス）（FR-RND-04。受け入れ条件 2 の比較相手）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、シーンの保存と読み込み（FR-ECS-06。`LoadSceneYaml`）
- テストシーンの一覧（FR-TST-04）
- 動作環境（Windows 11・DXR Tier 1.1）（NFR-01。`--print-environment`、RT のテストの段）、毎フレームのヒープ確保 0（NFR-11。`--count-allocations`）。どちらも 13 の前に作る（D-PH-65）

### 実装で確かめること

- 開発機（Arm64。D-ENV-14、D-ENV-13）の GPU とドライバで、DXR Tier 1.1 と `RayQuery`（SM 6.5 以上）が使えるか（Tier は手順 1 で確かめる。D-PH-66）。DXC の `-T cs_6_5` 以上でコンパイルできるか。使えないときの進め方は決めたこと 7。
- TLAS を毎フレーム作り直す時間（`test_sponza` の 1080p で）。NFR-07 の予算に効くときは、変わったインスタンスだけを更新する形（`PERFORM_UPDATE`）に替える（`RaytracingScene` の中だけで替えられる）。
- 受け入れ条件 1 の不一致が三角形の縁の画素に集まるか（GPU の交差判定の縁の扱いと、CPU の double の差）。集まるときは、その数を記録する（許容値は変えない）。
- 受け入れ条件 2 の値が、CSM の Depth Bias と Normal Bias（FR-RND-04 の決めたこと 6）でどれだけ変わるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. RT の影のマスクは、検証と SCGI のトレースの土台として作る。Deferred Lighting の影は CSM（D-RND-05）のままにする。
2. 遮蔽物が既知のテストシーンは `test_rt_shadow`（`Tests/Scenes/test_rt_shadow.scene`）。地面の平面の上に箱と球を 1 つずつ置き、Directional Light を斜めから当てる。FR-TST-04 の「機能を足すたびにテストシーンを足す」に従う。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: DXR Tier 1.1 未満の GPU では、起動ログに警告を書き、`RaytracingScene` と RT を使うパス（この要件、FR-GI-02〜06）を登録しない（DXR 非対応 GPU 向けフォールバック（FR-GI-08）は作らない。D-PH-22）。GPU のテストは名前に `[rt]` を付けて `TEST_SUITE("RequiresRaytracing")` に入れ、L1 の段から除いて別の段で回す。Tier 1.1 未満では `RT-SKIP:` の行を出し、`RunTests.bat` が理由付きの `[SKIP]` にする（NFR-01 の作業の計画の形。2026-11-23 に「`REQUIRE` で FAIL にする」から改めた。D-GI-13、NFR-01 の決めたこと 2）。SKIP は合格に数えないので、開発機（D-ENV-01）では PASS が要る。理由: 登録しない形にしておけば、フォールバックを足すときも登録の分かれ目の 1 か所で済む。
4. 自己解決（D-PH-31）: インスタンスの表の 1 行は、C++ と HLSL で共有するヘッダ `RaytracingInstance.h` の `RaytracingInstanceData` に置き、`InstanceID()` で引く。項目を足すときは、このヘッダとサイズの `static_assert` だけを直す。理由: SCGI とパストレーサが同じ読み方を使え、CPU のテストでも同じ型を使える。
5. 自己解決（D-PH-31）: 影のレイは、GBuffer の法線の方向へ始点をずらす（ずらす量は 暫定値 `kShadowRayNormalOffset = 0.01` m × カメラからの距離 / 10 m を下限 0.001 m で切ったもの）。`TMin` は 0、`TMax` は 1000 m。CPU の参照も同じ始点を使う。値は受け入れ条件 1 の不一致の値と一緒に記録し、最後の人の確認で決める。暫定値と決め方の置き場は [実装で確定すること](../../仕様書/実装で確定すること.md) §1.4（D-DOC-126）で、測った値は実装者が報告し、進める役が `main` で書き換える（D-PH-62）。理由: 両方の比較が同じ始点を使うので、値を変えても受け入れ条件 1 の意味が変わらない。
6. 自己解決（D-PH-31）: `test_rt_shadow` の値は、地面 20 m × 20 m の平面（内蔵の Plane）、1 m の箱（原点から x = −2 m）、半径 0.5 m の球（x = +2 m）、Directional Light は仰角 40°、方位 30°、カメラは高さ 6 m から原点を見下ろす固定のもの、解像度 512 × 512。理由: 2 つの影が平面の上で重ならずに画面に入り、配置の変更はシーンのファイルだけで済む。

8. 自己解決（D-PH-31）: TLAS は毎フレーム作り直す（ALLOW_UPDATE と PERFORM_UPDATE は使わない）。インスタンス数が小さい間は、構築の時間より単純さを取る。重くなったら更新に切り替える。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

7. 開発機（Arm64。D-ENV-14、D-ENV-13）で DXR Tier 1.1 か `RayQuery` が使えないと分かったときは、止めずに手順を進めてコードを作り、`[rt]` のテスト（`RequiresRaytracing`）が理由（Tier の値、コンパイルのエラー）付きの `[SKIP]` になることを、`RunTests.bat` の RT の段の結果で確かめる。SKIP は合格に数えない（D-GI-13、40_検証 §3.5）ので、この要件と RT を使う要件（FR-GI-02〜06）の状態は「実装済み・未検証」にし、補足に理由を書いて、まとまりの表の補足と [99_人の確認](../99_人の確認.md) で利用者に報告する。CPU だけのテスト（`ReferenceRaycaster` など）は通す。理由: D-GI-13 の SKIP の扱いのまま進め、ドライバや GPU が替わったときは同じテストを回し直すだけで済む。
