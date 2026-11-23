# FR-RND-01 Deferred 描画の骨格

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、§3.1 のパス表と GBuffer の表）、パス構成（D-RND-01）、GBuffer（D-RND-02。Depth の形式は D-RND-10）、Lit マテリアルと BRDF（D-RND-03）、Q-TOON-12、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、Material のファイル（D-ENG-60）、候補画像の扱い（D-TST-11、D-TST-12）、[40_検証](../../仕様書/品質/40_検証.md) §3.7 と §3.8 の `test_furnace`、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。名前は 02 と 03 の作業の計画（RenderGraph、RenderHardwareInterface、`RenderScene`、`BuiltinAssets`、`AssetRegistry`）に合わせた。

### 受け入れ条件（仕様書のまま）

確定: ホワイトファーネステスト（`test_furnace`。球と背景の輝度差 ≤ 2%。D-TST-04）。IBL がスタブの段階では、IBL のスタブが一様な定数の放射輝度（白、L = 1）を返し、拡散も鏡面も同じ定数の環境を受ける形で判定する。DFG LUT とマルチスキャッタリング補償がそろうのは大気散乱の空と環境光（FR-RND-05）なので、それまでに ≤ 2% に入らないときの扱いは暫定の扱い（案）で進める: 値を記録して「実装済み・未検証」に留め、FR-RND-05 のあとで同じテストを判定する。最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。画像テスト

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/PipelineState.h/.cpp`（足す） | `GraphicsPipelineDesc` | FR-RHI-02 の `GraphicsPipelineState` に、描画先の数と形式（最大 8。GBuffer は 4 ＋ Motion Vectors）、深度の形式と比較（`GREATER`。Reverse-Z。D-CNV-02）、深度の書き込みの有無、ステンシルの読み書きの設定、カリングの向き、ブレンドの設定を足す。設定は鍵として `PipelineCache`（FR-RHI-05）に渡せる形にする |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `SetRenderTargets(std::span<Texture*>, Texture* depth)`、`ClearDepthStencil()`、`SetStencilReference()`、`DrawIndexed()` | MRT と深度・ステンシルの設定。インデックス付きの描画（FR-RHI-06 の `GpuModel` のインデックス） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.h/.cpp` | `SDEngine::RenderPipeline::DeferredRenderer` | `Render(RenderGraph&, const RenderScene&, const RenderView&)` でパス表（D-RND-01）の順に、今あるパス（1 Depth Prepass、2 GBuffer、8 Deferred Lighting）を `AddPass` で登録する（URP の UniversalRenderer 相当）。まだ無いパスは登録しない。出力先は `ImportTexture` で取り込む |
| RenderPipeline | `RenderPipeline/RenderView.h` | `SDEngine::RenderPipeline::RenderView` | 1 つのビューの描画の入力: カメラ（FR-RHI-06 の `RenderPipeline::Camera`）、出力の大きさ、前のフレームのビュー射影。Scene View と Game View とヘッドレスで同じ形 |
| RenderPipeline | `RenderPipeline/GBuffer.h/.cpp` | `SDEngine::RenderPipeline::GBufferTargets`、`CreateGBufferTargets(RenderGraphBuilder&, width, height)` | GBuffer0〜3、Motion Vectors、Depth を D-RND-02 の形式（Depth は `D32_FLOAT_S8X24_UINT`。D-RND-10）で RenderGraph の一時リソースとして作り、6 つの `TextureHandle` を返す |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.h/.cpp` | `SDEngine::RenderPipeline::AddDepthPrepass()` | パス 1。不透明のメッシュの深度だけを書く（トゥーンの物体も入れる。Q-TOON-12）。深度は 0 で、ステンシルは 0 でクリアする。トゥーンの印は、トゥーンの描画経路（FR-TOON-03）で書く |
| RenderPipeline | `RenderPipeline/Passes/GBufferPass.h/.cpp` | `SDEngine::RenderPipeline::AddGBufferPass()` | パス 2。Lit マテリアルを GBuffer0〜3 に書き、Motion Vectors も出す。深度は Depth Prepass の値と `EQUAL` で比べ、書かない。GBuffer0 の A の Material Flags は URP の Deferred と同じビットの割り当て。GBuffer3 には Emission を書く |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.h/.cpp` | `SDEngine::RenderPipeline::AddDeferredLightingPass()` | パス 8。フルスクリーンで GBuffer を読み、Scene Color（`R16G16B16A16_FLOAT`）に書く。Directional ライトの直接光（`RenderScene` のライト。影は Shadows のスタブ）と IBL のスタブの環境光を足す。PunctualLights / GI もスタブ。ステンシルの印でトゥーンの画素を飛ばす（Q-TOON-12、D-RND-10）。GBuffer の無い画素（背景）は、IBL のスタブと同じ放射輝度を書く |
| RenderPipeline | `RenderPipeline/LitMaterial.h/.cpp` | `SDEngine::RenderPipeline::LitMaterialGpu`、`CreateLitMaterialGpu(Device&, const Asset::LitMaterialDesc&)` | Lit マテリアル（D-RND-03）の定数（Base Color、Metallic、Smoothness、Normal の強さ、Occlusion の強さ、Emission の色、Surface Type、Alpha Clipping と Threshold）と、テクスチャの bindless の番号（FR-RHI-04）を GPU のバッファに置く。テクスチャが無い欄は白（Normal は平らな法線）の内蔵テクスチャを指す |
| RenderPipeline | `RenderPipeline/MaterialCache.h/.cpp` | `SDEngine::RenderPipeline::MaterialCache` | `{guid, fileID}` から `LitMaterialGpu` を引く。初めて引いたときに `AssetRegistry`（FR-PRJ-05）でパスを引き、`Asset::LoadMaterial` で読んで作る。内蔵の既定のマテリアル（FR-PLC-03 の `BuiltinAssets`）も同じ表で引く。破棄は、使っていたフレームの GPU の完了のあと（D-ENG-53） |
| RenderPipeline | `RenderPipeline/FrameConstants.h` | `SDEngine::RenderPipeline::FrameConstants`、`ObjectConstants` | ビュー射影、その逆、前のフレームのビュー射影、画面の大きさ。物体ごとのワールド行列と前のフレームのワールド行列（モーションベクトル用）、マテリアルの番号 |
| RenderPipeline | `RenderPipeline/RenderScene.h`（足す） | `RenderItem::previous_world` | 前のフレームのワールド行列を描画項目に足す。FR-ECS-04 の `RenderExtractSystem` が、前のフレームの値をエンティティごとに持って入れる |
| Asset | `Asset/LitMaterialDesc.h` | `SDEngine::Asset::LitMaterialDesc` | Lit マテリアルの CPU のデータ（Base Color と `_BaseMap`、Metallic と `_MetallicGlossMap`、Smoothness、`_BumpMap` と強さ、`_OcclusionMap` と強さ、Emission の色と `_EmissionMap`、Surface Type、Alpha Clipping、Threshold、Double Sided）。粗さは Smoothness（D-CNV-05）。テクスチャは `{guid, fileID}` |
| Asset | `Asset/MaterialLoader.h/.cpp` | `SDEngine::Asset::LoadMaterial(std::string_view yaml)`、`LoadMaterialFile(path)` | Material のファイル（`.mat`。D-ENG-60）を rapidyaml で読み、`Result<LitMaterialDesc>` を返す（rapidyaml の例外はこの関数の中で捕まえる。D-ENG-14）。`--- !u!21 &2100000` の `m_Shader` が内蔵の Lit の固定 GUID であることを確かめ、`m_SavedProperties` の `m_TexEnvs` / `m_Floats` / `m_Colors` を URP の Lit のプロパティ名で引く。無いプロパティは URP の Lit の既定値。Asset は Core だけを参照する（D-ENG-60） |
| Asset | `Asset/BuiltinAssets.h/.cpp`（足す） | 内蔵の Lit シェーダの固定 GUID と fileID | D-ENG-60 の「内蔵のシェーダには固定の GUID」。FR-PLC-03 の内蔵アセットの表に足し、同じ仕組みで C# に生成して渡す |
| シェーダ | `Runtime/Shaders/DepthPrepass.hlsl`、`GBuffer.hlsl`、`DeferredLighting.hlsl` | `VSMain`、`PSMain` | 各パスのシェーダ。物体とマテリアルは bindless の番号をルート定数で受ける（D-ENG-03） |
| シェーダ | `Runtime/Shaders/Brdf.hlsli` | `DiffuseLambert`、`SpecularGgx`（`D_GGX`）、`VisibilitySmithHeightCorrelated`、`FresnelSchlick` | D-RND-03 の BRDF。粗さは `perceptualRoughness = 1 - smoothness`、`roughness = perceptualRoughness²`（URP と同じ）。マルチスキャッタリング補償と Specular Occlusion の入口（係数 1 を返す関数）を置き、DFG LUT は FR-RND-05 で足す |
| シェーダ | `Runtime/Shaders/GBufferEncoding.hlsli` | `EncodeNormalOct24`、`DecodeNormalOct24`、Material Flags の定数 | 法線の八面体エンコードを 24bit（12bit × 2）に詰めて GBuffer2 の RGB に書く（D-RND-02）。Material Flags のビットは URP の Deferred と同じ |
| シェーダ | `Runtime/Shaders/LightingStubs.hlsli` | `SampleIblDiffuseStub`、`SampleIblSpecularStub`、`ShadowStub`、`PunctualLightsStub`、`GiStub` | IBL のスタブは拡散も鏡面も白、L = 1 の一様な放射輝度を返す。Shadows は 1、PunctualLights と GI は 0 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/GBufferEncodingTests.cpp` | — | 八面体エンコードの往復と、Material Flags の詰め方を CPU で確かめる（HLSL と同じ式を `RenderPipeline/GBufferEncoding.h` に写す） |
| テスト | `Tests/Runtime.Tests/Asset/MaterialLoaderTests.cpp` | — | `.mat` を読んだ `LitMaterialDesc` の値が、ファイルに書いた値と一致すること。`m_Shader` が Lit でないときと、YAML が壊れているときに失敗を返すこと |
| テスト | `Tests/Runtime.Tests/RenderPipeline/FurnaceTests.cpp` | — | 受け入れ条件 1。`test_furnace` と同じ配置の `RenderScene` を C++ で組み、Scene Color を読み戻して球ごとの輝度差を測る（doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/MotionVectorTests.cpp` | — | 既知の速さで動かした物体を 2 フレーム描き、Motion Vectors を読み戻して比べる |
| テストデータ | `Tests/Data/Material/known_lit.mat`、`.meta` | — | 既知の値の `.mat`（D-ENG-60）と `.meta`（`NativeFormatImporter`。D-ENG-59）。C++ と C# で共有する（D-TST-09）。FR-INS-08 の `MaterialSerializer` の往復のテストも読む |
| テストシーン | `Tests/Scenes/test_furnace.scene`、球の `.mat` 6 つ（`Tests/Data/Material/Furnace/`。決めたこと 7） | — | Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1 の組み合わせの 6 つの球（内蔵の Sphere。FR-PLC-03）を並べる（[40_検証](../../仕様書/品質/40_検証.md) §3.8）。カメラは固定。ライトは置かない（環境は IBL のスタブ） |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- モーションベクトルは Unity と同じく、今のフレームの位置 − 前のフレームの位置を UV の単位で書く（TAA とジッタ（FR-RND-06）で使う）。
- glTF メッシュの簡易描画（FR-RHI-06）の `SimpleMeshRenderer` は、このパス構成に置き換える。
- 描画データは ECS から取り出したもの（FR-ECS-04 の `RenderScene`）を使い、パスは ECS を直接見ない。
- 毎フレームのヒープ確保をしない（NFR-11、D-ENG-37）。パスの `execute` のキャプチャは `PassFunction` の上限（FR-RG-01）に収める。

### 手順

1. `Asset::LitMaterialDesc` と `LoadMaterial` を作る。テストを先に書く（下の 1）。`Tests/Data/Material/known_lit.mat` を置く。
2. `BuiltinAssets` に内蔵の Lit シェーダの固定 GUID を足し、C# への生成物を作り直す（`Tools/sd.ps1 protocol` と同じ流れ。生成物は手で直さない）。
3. `GBufferEncoding.h`（CPU）と `GBufferEncoding.hlsli` を作り、往復のテストを通す（下の 2）。
4. RenderHardwareInterface に MRT、深度・ステンシル、インデックス付きの描画を足す。
5. `GBufferTargets`、`FrameConstants`、`LitMaterialGpu`、`MaterialCache`、3 つのパスとシェーダ、`DeferredRenderer` を作る。`Brdf.hlsli` と `LightingStubs.hlsli` を作る。
6. `FurnaceTests` を書いて通す（下の 3）。球ごとの輝度差をログに書く。
7. `RenderItem::previous_world` を足し、`MotionVectorTests` を通す（下の 4）。
8. Runtime.exe の描画の入口（FR-ECS-04 で `RenderScene` を受け取る形にしたもの）を `DeferredRenderer` に替え、`SimpleMeshRenderer` を消す。
9. `Tests/Scenes/test_furnace.scene` と球の `.mat` を置き、`Runtime.exe --scene test_furnace --compare Tests/Images/test_furnace.png --gpu-validation` で候補を作る（候補が無いときは書いて承認待ちに数える。FR-TST-01）。
10. 前のテストシーン（`test_sponza`、`test_primitives` など）の候補画像が変わるので、D-TST-12 のとおりに扱う（下の動作検証の表）。

### テストコード

```cpp
// Tests/Runtime.Tests/Asset/MaterialLoaderTests.cpp
TEST_CASE("LoadMaterial reads the URP Lit properties of a .mat file")
{
    const auto desc = SDEngine::Asset::LoadMaterialFile(TestDataPath("Material/known_lit.mat"));
    REQUIRE(desc.has_value());
    CHECK(desc->base_color == SDEngine::Float4{0.8f, 0.4f, 0.2f, 1.0f});
    CHECK(desc->metallic == doctest::Approx(1.0f));
    CHECK(desc->smoothness == doctest::Approx(0.25f));
    CHECK(desc->surface_type == SDEngine::Asset::SurfaceType::Opaque);
}

TEST_CASE("LoadMaterial fails when m_Shader is not the built-in Lit")
{
    CHECK_FALSE(SDEngine::Asset::LoadMaterial(MakeMatYaml({.shader_guid = UNKNOWN_GUID})).has_value());
}

// Tests/Runtime.Tests/RenderPipeline/GBufferEncodingTests.cpp
TEST_CASE("octahedral 24-bit normal encoding round-trips within one quantization step")
{
    for (const SDEngine::Float3 normal : FibonacciSphere(4096))
    {
        const SDEngine::Float3 decoded = DecodeNormalOct24(EncodeNormalOct24(normal));
        CHECK(Dot(normal, decoded) >= MIN_COSINE);  // 12bit × 2 の量子化の幅から求めた値
    }
}

// Tests/Runtime.Tests/RenderPipeline/FurnaceTests.cpp（受け入れ条件 1）
TEST_CASE("white furnace: every sphere is within 2% of the background luminance")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = MakeFurnaceScene();  // test_furnace と同じ 6 つの球とカメラ
    const FloatImage scene_color = RenderSceneColor(gpu, scene, 512, 256);  // R16G16B16A16_FLOAT を読み戻す
    const float background = MeanLuminance(scene_color, BackgroundMask(scene));
    for (const auto& [index, sphere] : std::views::enumerate(scene.items))
    {
        const float difference = std::abs(MeanLuminance(scene_color, SphereMask(scene, index)) - background) / background;
        LogInfo("furnace sphere {}: {:.4f}", index, difference);
        CHECK(difference <= GetTolerance("white_furnace"));  // 0.02（Tests/tolerances.json）
    }
    CHECK(gpu.GetDebugMessageCount() == 0);
}

// Tests/Runtime.Tests/RenderPipeline/MotionVectorTests.cpp
TEST_CASE("motion vectors are the UV difference between this and the previous frame")
{
    // 画面の中央の箱を、2 フレーム目で x に 8 画素ぶん動かす。中央の画素の MV が (8 / width, 0) と一致する
}
```

- 球と背景の画素の分け方（`SphereMask`、`BackgroundMask`）は、球の投影の円から縁を 2 画素除いた範囲にする（縁は 1 画素の中で球と背景が混ざるため）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ホワイトファーネステスト（輝度差 ≤ 2%） | `FurnaceTests`（doctest の GPU のテスト。D-TST-11）で、球ごとに球の画素と背景の画素の平均輝度の差を測って記録する。どれかが ≤ 2% に入らないときは、`RunTests.bat` の別の行のまま FAIL にし、状態を「実装済み・未検証」にする（決めたこと 5） | `Build/test-log.txt` の球ごとの輝度差の 6 行と、doctest の結果 |
| 画像テスト | ヘッドレス実行（FR-TST-01）で `test_furnace` を描き、候補（`Tests/Images/test_furnace.png`）と比べる（`Runtime.exe --compare`。D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする（`--gpu-validation`） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）Material の読み込み | `MaterialLoaderTests`（L1） | `Build/test-results.txt` の該当行 |
| （補助）モーションベクトル | `MotionVectorTests`（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (2)（切れない）: 簡易ライティングを Deferred に替えるので、`test_sponza`、`test_primitives` など、メッシュを描く前のシーンの候補を、未承認（`approved: false`）のものに限って作り直し、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く | `Tests/Images/manifest.json`、40_検証 §3.9 の行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。`--count-allocations`） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- glTF メッシュの簡易描画（FR-RHI-06）、bindless とテクスチャ読み込み（FR-RHI-04）、シェーダのホットリロード（FR-RHI-05 の `PipelineCache`）
- Render Graph のパス登録（FR-RG-01）、実行順とバリアの自動決定（FR-RG-02）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、GUID と .meta（FR-PRJ-05 の `AssetRegistry`）、内蔵プリミティブ（FR-PLC-03 の `BuiltinAssets` と Sphere）

### 実装で確かめること

- 八面体エンコードを 12bit × 2 に詰めて `R8G8B8A8_UNORM` の RGB に入れたとき、`MIN_COSINE` をいくつにできるか（量子化の幅から求め、テストに書く）。
- Depth Prepass と GBuffer の深度の比較（`EQUAL`）で、同じ頂点シェーダの結果が一致して穴が出ないこと（出るときは、2 つのパスで頂点シェーダの式を同じ関数にする。`precise` を付ける）。
- Material Flags の URP のビットの割り当て（URP の `UnityGBuffer.hlsl` で確かめ、取得した日付とファイルの版をコメントに書く）。
- IBL のスタブの段階の輝度差の値（マルチスキャッタリング補償が無いので、粗い金属の球が暗くなると見込む）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Depth は `D32_FLOAT_S8X24_UINT` にし、ステンシルでトゥーンの画素を飛ばす（D-RND-10 で仕様書は直してある）。
2. GBuffer0 の A の Material Flags は、URP の Deferred の Material Flags と同じビットの割り当てにする。
3. `test_furnace` は、Base Color 白、Metallic 0 と 1、Smoothness 0 / 0.5 / 1 の組み合わせの 6 つの球を並べ、球ごとに輝度差を記録する。
4. モーションベクトルは、今のフレームの位置 − 前のフレームの位置を UV の単位で書く（Unity と同じ）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

5. 自己解決（D-PH-31）: `FurnaceTests` は、CHECK と許容値（`white_furnace` の 0.02）を変えずに残す。`RunTests.bat` では、このテストだけを別の行（`L1 furnace`）に分けて実行して出し、≤ 2% に入らなければその行は FAIL のまま、FR-RND-01 の状態を「実装済み・未検証」にして球ごとの値を補足に書く。ほかの要件の検証は、その行を除いた行で判断して先へ進み（テストの削除・skip、許容値の書き換えはしない。[development-rules](../../development-rules.md) §2.2）、「大気散乱の空と環境光」（FR-RND-05）のあとで同じテストで判定し直す（仕様書の「実装で確定すること」の IBL スタブ段階のホワイトファーネスの行）。理由: 失敗を隠さずに見せ続けられ、FR-RND-05 で直ったときにそのまま PASS に変わる。
6. 自己解決（D-PH-31）: 固定露出と暫定トーンマップ（FR-RND-02）ができるまでは、Scene Color（HDR）を 0〜1 に切って `R8G8B8A8_UNORM_SRGB` の出力へ写す仮のパス（`AddTemporaryOutputCopyPass`）で描き、候補の PNG を作る。FR-RND-02 でこのパスを Tonemap のパスに置き換え、`test_furnace` の未承認の候補を作り直す（D-TST-12 の (2)。FR-RND-02 の動作検証の表に書いてある）。理由: 置き換えるのがパス 1 つで済み、候補の作り直しは決まった手順に乗る。
7. 自己解決（D-PH-31）: 6 つの球の `.mat` は、`.meta` と一緒に共有のテスト用データの置き場所（D-TST-09）の `Tests/Data/Material/Furnace/` に置く。`AssetRegistry`（FR-PRJ-05）は走査するフォルダの並びを受け取る形にし、既定は `Assets/` だけ。Runtime.exe に起動の引数 `--asset-root <フォルダ>`（何回でも付けられる）を足し、テストの実行は `--asset-root Tests/Data` を付ける。引数の名前は、作るときに 40_検証 の起動の引数の注に足す（FR-SV-08 の `--draw-mode` と同じ扱い）。理由: 走査の範囲を引数で足すだけで、ほかのテストのデータも同じ仕組みで読める。
