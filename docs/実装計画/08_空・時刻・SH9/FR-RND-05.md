# FR-RND-05 大気散乱の空と環境光

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、§3.2、D-RND-03、D-RND-06、D-RND-10、Q-TOD-03）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表と §3.8、[実装で確定すること](../../仕様書/実装で確定すること.md)、決定記録（D-TOD-04、D-ENG-52、D-TST-09、D-TST-11、D-TST-12、D-ENG-59、D-ENG-61）、[coding-style](../../rules/coding-style.md)、[cpp-runtime](../../rules/cpp-runtime.md) から作った。名前は前のまとまりの作業の計画（02 の RenderGraph、03 の Volume と `RenderExtractSystem`、06 の `DeferredLightingPass` と `LightingStubs.hlsli`、07 の `ToonAmbient`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. `test_sky` で太陽高度を直接与える 3 パターンの画像テスト。`test_sky` は、新しいテストシーンとして [40_検証](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）（3 つの太陽高度の初めの案は 60°、15°、2°）。時刻を与える 4 パターンの画像テスト（`test_time_of_day`。FR-TOD-03）とは別のテストで、両方残す（空は時刻の仕組みより先に作る）。
2. SH9 の各係数が CPU 参照実装と絶対誤差 ≤ 1e-4。
3. Box Projection は、レイと箱の交点を CPU で解いた値と ≤ 1e-5（解析解なので値を絞れる）。
4. 空の輝度は、暫定値（案）「大気散乱を CPU 参照実装で同じ式で解いた値と、方向 16 点で相対誤差 ≤ 2%」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。LUT の解像度で誤差が決まる）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/PhysicallyBasedSky.h/.cpp` | `SDEngine::RenderPipeline::PhysicallyBasedSky` | Physically Based Sky オーバーライド（`VolumeComponent` の派生。自己登録のマクロで、カテゴリは Sky。D-VOL-10）。項目は HDRP の Physically Based Sky のうち Hillaire 2020 の LUT が使うもの（惑星の半径、Rayleigh / Mie / Ozone の係数と高さ、地面の色など）だけ。名前と既定値は HDRP のドキュメントのとおりにし、出典の URL をコメントに書く（D-CNV-06）。パラメータの型は D-VOL-02 の型（`ClampedFloat`、`MinFloat`、`Color`） |
| RenderPipeline | `RenderPipeline/Sky/AtmosphereParameters.h/.cpp` | `SDEngine::RenderPipeline::AtmosphereParameters`、`MakeAtmosphereParameters(const PhysicallyBasedSky&)` | VolumeStack のブレンド後の値を、シェーダの定数の形（km の単位の半径、係数の配列）に変える。CPU 参照実装も同じ構造体を受け取る |
| RenderPipeline | `RenderPipeline/Sky/AtmosphereLutPasses.h/.cpp` | `AddTransmittanceLutPass`、`AddMultiScatteringLutPass`、`AddSkyViewLutPass`、`AtmosphereLuts` | Hillaire 2020 の 3 つの LUT を作るコンピュートのパス（D-RND-06）。解像度は論文の値（Transmittance 256×64、Multi-scattering 32×32、Sky-View 192×108）から始め、`AtmosphereLutSizes` の 1 か所に置く。毎フレーム `RenderGraph::AddPass` で登録する（Q-TOD-03）。`AtmosphereLuts` は 3 つの `TextureHandle` をまとめて返す |
| RenderPipeline | `RenderPipeline/Sky/SkyPass.h/.cpp` | `AddSkyPass` | パス 11（Sky / Atmosphere。D-RND-01）。深度が奥（Reverse-Z の 0）の画素だけに、Sky-View LUT から Scene Color の背景を描く。`DeferredRenderer` のパスの並びに足す |
| RenderPipeline | `RenderPipeline/Sky/EnvironmentCube.h/.cpp` | `SDEngine::RenderPipeline::EnvironmentCube` | 環境キューブ（Sky-View LUT から 6 面を描く）、鏡面プリフィルタ済みキューブ（mip ごとに粗さを割り当てる）、SH9 の係数のバッファを持つ。太陽の向きか `AtmosphereParameters` が前と違うときだけ作り直す（D-RND-06）。この要件では 6 面を 1 フレームで作り直す。面を数フレームに分ける更新は「太陽の向きへの空・影・環境光の追従」（FR-TOD-03）で足す。テクスチャは RenderGraph の外で持ち、`ImportTexture` で渡す |
| RenderPipeline | `RenderPipeline/Lighting/Sh9.h/.cpp` | `SDEngine::RenderPipeline::Sh9Coefficients`、`AddProjectSh9Pass` | SH9（RGB × 9 係数）の型と、キューブから SH9 に射影するコンピュートのパス（立体角で重み付けした和）。係数の並びと基底の定数は、CPU 参照実装と同じヘッダの値を使う |
| RenderPipeline | `RenderPipeline/Lighting/DfgLutPass.h/.cpp` | `AddDfgLutPass` | Split-sum の DFG LUT（D-RND-03）。マルチスキャッタリング補償にも使う。起動時に 1 度だけ作る |
| RenderPipeline | `RenderPipeline/Lighting/ReflectionProbeData.h` | `SDEngine::RenderPipeline::ReflectionProbeData` | `RenderScene` に入れる Reflection Probe の描画用データ（ワールドの箱の中心と大きさ、Box Projection の有無、キャプチャの位置）。RenderPipeline は Scene を参照しない |
| RenderPipeline | `RenderPipeline/Lighting/ReflectionProbeCapture.h/.cpp` | `SDEngine::RenderPipeline::ReflectionProbeCapture` | ベイクの仕組みは作らず、Reflection Probe を置いたとき、動かしたとき、環境キューブを作り直したときに、実行時にプローブの位置から 6 面をキャプチャして鏡面プリフィルタを掛ける |
| RenderPipeline | `RenderPipeline/Lighting/EnvironmentLighting.h` | `SDEngine::RenderPipeline::EnvironmentLighting` | Deferred Lighting と MToon に渡す環境光の束（プリフィルタ済みキューブ、DFG LUT、SH9 のバッファ、Reflection Probe の一覧、Environment Intensity と Reflection Intensity。この要件では既定の 1。D-RND-10） |
| RenderPipeline（変更） | `RenderPipeline/Passes/DeferredLightingPass.h/.cpp`（FR-RND-01） | — | IBL のスタブを、プリフィルタ済みキューブ ＋ DFG LUT（鏡面）、SH9（拡散）、Reflection Probe の Box Projection に替える。マルチスキャッタリング補償を DFG LUT で入れる（`Brdf.hlsli` の入口） |
| RenderPipeline（変更） | `RenderPipeline/Toon/ToonAmbient.h/.cpp`（FR-TOON-02） | `ToonAmbient` | SH9 の L0 の形で返していた定数の環境光（D-TOON-09）を、`EnvironmentCube` の SH9 に差し替える（[12_描画](../../仕様書/描画/12_描画.md) §3.2）。GI Equalization の式は変えない |
| RenderPipeline（変更） | `RenderPipeline/RenderScene.h/.cpp`（FR-ECS-04） | `RenderScene` | 太陽（ライトの向き、色、照度）と `ReflectionProbeData` の一覧を足す |
| Scene | `Scene/ReflectionProbe.h/.cpp` | `SDEngine::Scene::ReflectionProbe` | Reflection Probe コンポーネント。データだけ（D-ECS-05）。`box_size`（既定 10, 10, 10）、`box_offset`（既定 0, 0, 0）、`box_projection`（既定 false）。型情報の名前は Unity のシリアライズ名から `m_` を除いたもの（`boxSize`、`boxOffset`、`boxProjection`。D-ENG-61 (7)）。`SDENGINE_COMPONENT` で登録し、クラス ID は Unity の Reflection Probe と同じ 215（D-ENG-59 (A)）。Add Component の一覧に出る（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の Add Component の注） |
| Scene | `Scene/Lighting/SunLight.h/.cpp` | `SDEngine::Scene::ResolveSunLight(const Scene&)` | 太陽にするライトのエンティティを返す（無ければ空）。この要件では、シーンで最も明るい Directional Light（Lighting の Sun Source が空のときの規則。D-TOD-04）。Sun Source の参照は「Lighting ウィンドウの Environment」（FR-LGT-01）で足す |
| Runtime.exe（変更） | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | `RenderExtractSystem` | `ResolveSunLight` で決めた太陽と、Reflection Probe（Transform のワールド行列で箱をワールドにする）を `RenderScene` に詰める。コンテナは使い回す（NFR-11） |
| シェーダ | `Runtime/Shaders/Sky/AtmosphereCommon.hlsli` | `RayleighPhase`、`CornetteShanksMiePhase`、`SampleMedium`、`RayIntersectSphere` ほか | 大気の媒質と位相関数の式。CPU 参照実装と同じ式（同じ定数）にする |
| シェーダ | `Runtime/Shaders/Sky/`: `TransmittanceLut.hlsl`、`MultiScatteringLut.hlsl`、`SkyViewLut.hlsl`、`Sky.hlsl`、`EnvironmentCubeFace.hlsl` | `CSMain`、`VSMain`、`PSMain` | 3 つの LUT、空の背景、環境キューブの面 |
| シェーダ | `Runtime/Shaders/Lighting/`: `PrefilterSpecular.hlsl`、`ProjectSh9.hlsl`、`DfgLut.hlsl`、`BoxProjection.hlsli`、`Sh9.hlsli` | `CSMain`、`BoxProjectDirection`、`EvaluateSh9Irradiance` | 鏡面プリフィルタ、SH9 の射影と評価、DFG LUT、Box Projection |
| シェーダ（テスト用） | `Runtime/Shaders/Lighting/BoxProjectionReadback.hlsl`、`Runtime/Shaders/Sky/SkyRadianceReadback.hlsl` | `CSMain` | 与えたレイ（または方向）の Box Projection の交点と、Sky-View LUT から引いた空の輝度をバッファに書くテスト用のシェーダ（FR-RND-02 の `ExposureReadback.hlsl` と同じ置き方） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AtmosphereReference.h/.cpp` | `IntegrateSkyRadianceReference`、`ProjectSh9Reference`、`IntersectBoxReference` | 大気散乱（LUT を使わず、同じ式を double で積分する）、SH9 の射影、レイと箱の交点の CPU 参照実装（テストの期待値。ランタイムには入れない） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/`: `Sh9Tests.cpp`、`BoxProjectionTests.cpp`、`SkyRadianceTests.cpp` | — | 受け入れ条件 2〜4（GPU で求めて読み戻す doctest の GPU のテスト。D-TST-11） |
| Tests | `Tests/Runtime.Tests/Scene/SunLightTests.cpp` | — | 最も明るい Directional Light が選ばれる（CPU） |
| テストシーン | `Tests/Scenes/test_sky_60.scene`、`test_sky_15.scene`、`test_sky_2.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。水平な地面の平面、地平線と天頂が入るカメラ、Directional Light、Global Volume（Physically Based Sky と固定露出）。太陽高度 60°、15°、2° をシーンファイルを分けて与える（ヘッドレス実行の CLI を広げない）。候補画像は `Tests/Images/test_sky_60.png` などで、`manifest.json` に `approved: false` で載せる |

- Volume の置き場所は D-ENG-52 の (2)（`VolumeParameter`、`VolumeComponent` などは RenderPipeline、`Volume` コンポーネントは Scene）。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52 の (5)）。
- 毎フレーム通るパスとシステムは、定常状態でヒープを確保しない（D-ENG-37、NFR-11）。LUT とキューブは起動時か、解像度が変わったときだけ作る。
- 距離の単位は、シーンは m、大気の式は km（HDRP と論文に合わせる）。変換は `MakeAtmosphereParameters` の 1 か所で行う。

### 手順

0. 前の要件の形を確かめる: `DeferredLightingPass` の IBL のスタブの入口（`LightingStubs.hlsli` の `SampleIblStub`）、`ToonAmbient` の SH9 の L0 の形、`RenderScene` の並び、`VolumeComponent` の自己登録のマクロ、新しいコンポーネントは、今あるコンポーネントと同じ `Scene/` の直下に置く（FR-TOON-05 の決めたこと 3）。
1. CPU 参照実装（`AtmosphereReference`）と `AtmosphereParameters` を作る。CPU だけの単体テストで、透過率が距離 0 で 1、地平線の下で 0 になることを確かめる。
2. SH9 を作る。テストを先に書く（下の 1）。`Sh9.hlsli` と CPU 参照実装の基底の定数は、同じ値を書いたヘッダを両方が読む形にする（07 の `MToonShading.h` と同じく、`Runtime/Shaders/` を C++ の include のパスに足す）。
3. Box Projection を作る。テストを先に書く（下の 2）。
4. Transmittance、Multi-scattering、Sky-View の 3 つの LUT のパスと `PhysicallyBasedSky` を作る。テストを先に書く（下の 3）。16 方向の相対誤差と、LUT の解像度をログに出す。
5. `AddSkyPass` を `DeferredRenderer` のパス 11 の位置に足す。
6. `EnvironmentCube`（環境キューブ、鏡面プリフィルタ、SH9）と `AddDfgLutPass` を作り、`DeferredLightingPass` の IBL のスタブを替える。`ToonAmbient` を SH9 に差し替える。
7. `ReflectionProbe` コンポーネント、`ReflectionProbeData`、`ReflectionProbeCapture` を作り、Deferred Lighting で Box Projection を引く。
8. `ResolveSunLight` を作る。テストを先に書く（下の 4）。`RenderExtractSystem` で太陽と Reflection Probe を `RenderScene` に詰める。
9. `test_sky` の 3 つのシーンを作り、`Runtime.exe --scene test_sky_60 --frames N --capture` で候補画像を作って `Tests/Images/manifest.json` に `approved: false` で足す。40_検証 §3.8 の `test_sky` の行と中身が合っていることを確かめる。
10. D-TST-12 の (2): 前のテストシーンの未承認の候補画像を作り直し、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く（下の動作検証の表）。
11. 「Deferred 描画の骨格」（FR-RND-01）の `test_furnace` のホワイトファーネスを、DFG LUT とマルチスキャッタリング補償がそろった状態で判定し直し、FR-RND-01 の状態の欄に結果を書く（[実装で確定すること](../../仕様書/実装で確定すること.md) の「IBL スタブ段階のホワイトファーネス」）。 `test_furnace` と `test_sponza` の候補画像も作り直し、変更理由を記録して「99 人の確認」に渡す（D-TST-21、D-PH-54）。

### テストコード（`Tests/Runtime.Tests/RenderPipeline/`、`Tests/Runtime.Tests/Scene/`）

```cpp
// RenderPipeline/Sh9Tests.cpp（受け入れ条件 2）
TEST_CASE("SH9 projected on the GPU matches the CPU reference within 1e-4 per coefficient")
{
    // 解析的に作った既知の放射輝度（L0 と L1 と L2 を含む関数）をキューブに書き、
    // GPU（AddProjectSh9Pass）と CPU（ProjectSh9Reference）で射影して比べる
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    REQUIRE(device.has_value());
    const auto cube_texels = MakeAnalyticCube(CUBE_SIZE);           // テストの中で作る
    const Sh9Coefficients expected = ProjectSh9Reference(cube_texels, CUBE_SIZE);
    const Sh9Coefficients actual = ...;                               // キューブを上げ、パスを 1 回実行して読み戻す
    for (uint32_t i = 0; i < 9; ++i)
    {
        for (uint32_t c = 0; c < 3; ++c)
        {
            CHECK(std::abs(actual.coefficients[i][c] - expected.coefficients[i][c]) <= 1e-4);
        }
    }
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// RenderPipeline/BoxProjectionTests.cpp（受け入れ条件 3）
TEST_CASE("box projection on the GPU matches the analytic ray-box intersection within 1e-5")
{
    // 箱の中の数点から、軸に平行な向き、斜めの向き、角に向かう向きのレイを並べる
    const std::vector<BoxProjectionCase> cases = MakeBoxProjectionCases();
    const std::vector<SDEngine::Float3> actual = ...;  // BoxProjectionReadback.hlsl で求めて読み戻す
    REQUIRE(actual.size() == cases.size());
    for (const auto& [index, test_case] : std::views::enumerate(cases))
    {
        const SDEngine::Float3 expected = IntersectBoxReference(test_case);
        CHECK(MaxAbsDifference(actual[index], expected) <= 1e-5);
    }
}

// RenderPipeline/SkyRadianceTests.cpp（受け入れ条件 4。暫定値の 2% で判定し、測った値を出す）
TEST_CASE("sky radiance from the LUTs matches the CPU reference in 16 directions")
{
    const AtmosphereParameters atmosphere = MakeAtmosphereParameters(PhysicallyBasedSky{});  // 既定値
    const std::array<SDEngine::Float3, 16> directions = MakeSkyTestDirections();
    for (const float sun_elevation_degrees : {60.0f, 15.0f, 2.0f})
    {
        const std::vector<SDEngine::Float3> actual = ...;  // SkyRadianceReadback.hlsl で読み戻す
        double max_relative_error = 0.0;
        for (const auto& [index, direction] : std::views::enumerate(directions))
        {
            const auto expected = IntegrateSkyRadianceReference(atmosphere, direction, sun_elevation_degrees);
            max_relative_error = std::max(max_relative_error, MaxRelativeError(actual[index], expected));
        }
        MESSAGE("sun ", sun_elevation_degrees, " deg: max relative error ", max_relative_error);
        CHECK(max_relative_error <= 0.02);
    }
}

// Scene/SunLightTests.cpp
TEST_CASE("ResolveSunLight picks the brightest directional light when no sun source is set")
{
    SDEngine::Scene::Scene scene;
    const auto dim = AddLight(scene, LightType::Directional, 1.0f);
    const auto bright = AddLight(scene, LightType::Directional, 3.0f);
    AddLight(scene, LightType::Point, 100.0f);                        // Directional でないものは選ばない
    CHECK(SDEngine::Scene::ResolveSunLight(scene) == bright);
    CHECK(SDEngine::Scene::ResolveSunLight(SDEngine::Scene::Scene{}) == std::nullopt);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 許容値（1e-4、1e-5、2%）は `Tests/tolerances.json`（FR-TST-01）に置き、テストはそこから読む。
- 16 方向は、天頂、地平線のすぐ上、太陽の方位とその反対を含むように、方位と仰角を組み合わせて決める（`MakeSkyTestDirections` の 1 か所）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `test_sky` 3 パターンの画像テスト | `RunTests.bat` の L2 で、ヘッドレス実行（FR-TST-01）が 3 つのシーンを `--compare Tests/Images/test_sky_<高度>.png --debug-layer --gpu-validation` で描き、候補と比べる（承認前は候補との差。U-03-4。許容値は D-TST-04 の画像テスト行） | `Build/test-results.txt` の L2 の 3 行、`Tests/Images/manifest.json` の候補の行 |
| 2. SH9 ≤ 1e-4 | `Sh9Tests`（doctest の GPU のテスト） | `Build/test-log.txt` の doctest の結果 |
| 3. Box Projection ≤ 1e-5 | `BoxProjectionTests`（doctest の GPU のテスト） | 同上 |
| 4. 空の輝度（暫定 16 方向 ≤ 2%） | `SkyRadianceTests`。測った最大の相対誤差と LUT の解像度をログに出し、[実装で確定すること](../../仕様書/実装で確定すること.md) の「空の輝度」の行に記録する（記録は進める役が docs に書く） | `Build/test-log.txt` の MESSAGE の行 |
| （関連）太陽にするライト | `SunLightTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）ホワイトファーネス | FR-RND-01 の `test_furnace` を、DFG LUT とマルチスキャッタリング補償がそろった状態で判定し直す（[12_描画](../../仕様書/描画/12_描画.md) の FR-RND-01） | `Build/test-results.txt` の該当行と、球ごとの輝度差 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (2)（切れない）: IBL のスタブ（FR-RND-01）を本物の IBL と DFG LUT に、トゥーンの定数の環境光（FR-TOON-02）を SH9 に替えるので、06 の `test_furnace`、`test_clustered_lights`、`test_shadows` と、07 の `test_toon`、`test_skinning_pose`、`test_animation_pose`（ほかに環境光を受ける前のテストシーンがあれば同じ）の候補は、未承認（`approved: false`）のものに限って作り直してよい。作り直したら、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く。承認済みの golden は書き換えない | 変更履歴の行、`Tests/Images/manifest.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11）、自分のコードの警告 0 | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 空が見えることは、`test_sky` の 3 枚の出力画像を証拠に残す（L3 の代わりにはしない）。

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、固定露出と暫定トーンマップ（FR-RND-02）、影（CSM・シャドウアトラス）（FR-RND-04）
- Volume のコア（FR-VOL-01）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、コンポーネントの型情報（Reflection）登録（FR-ECS-05）
- MToon のシェーディング（FR-TOON-02。GI Equalization を SH9 に替えるため）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- Physically Based Sky の項目の名前と既定値を、HDRP のドキュメントで確かめる。Hillaire 2020 の LUT が使わない項目は足さない。
- CPU 参照実装の積分の刻み（double で、刻みを倍にしても値が 1e-4 の相対差より動かない数）を確かめてから、受け入れ条件 4 の比較に使う。
- 16 方向の相対誤差が 2% に入らないときは、LUT の解像度を上げて測り直し、解像度ごとの値を記録する。仕様の値（暫定 2%）は変えない。
- 環境キューブとプリフィルタの解像度で、受け入れ条件 2 と 1 の結果がどう変わるかを記録する（決めたことの 4）。
- コンピュートのパイプラインと UAV の作り方は、02 で作った RenderHardwareInterface の形に合わせる。足りなければ、RenderHardwareInterface に足す。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_sky` の中身: 水平な地面の平面、地平線と天頂が入るカメラ、Directional Light、Global Volume（Physically Based Sky と固定露出）。太陽高度 60°、15°、2° の 3 パターンは、シーンファイルを分けて与える。40_検証 §3.8 に書く（仕様書の変更）。
2. Physically Based Sky の項目は、HDRP の項目のうち Hillaire 2020 の LUT が使うものだけ。名前と既定値は HDRP のドキュメントのとおりで、出典の URL を付ける（D-CNV-06）。
3. Reflection Probe はベイクせず、置いたとき、動かしたとき、環境キューブを作り直したときに実行時にキャプチャする。項目は Unity と同じ名前で Box Size、Box Offset、Box Projection だけ。
4. 3 つの LUT の解像度は Hillaire 2020 の論文の値から始め、測った誤差を記録する。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

5. 自己解決（D-PH-31）: 「最も明るい Directional Light」は、Intensity（lux）× Color の輝度（Rec.709 の係数 0.2126、0.7152、0.0722）で比べ、同じ値なら Hierarchy の順で先のものを選ぶ。有効でない（コンポーネントかエンティティが無効の）ライトは除く。比べ方は `FindBrightestDirectionalLight()` の 1 か所に置き、Lighting（FR-LGT-01）と Time Of Day（FR-TOD-03）の両方がこれを呼ぶ。理由: 色付きのライトも見た目の明るさで選べ、比べ方を変えるときも 1 か所で済む。
6. 自己解決（D-PH-31）: 暫定値を `EnvironmentSettings` の 1 か所に置く。環境キューブと Reflection Probe のキャプチャは 1 面 128 × 128（Unity の Reflection Probe の既定）、`R16G16B16A16_FLOAT`。鏡面プリフィルタは同じキューブの mip 8 段（128 から 1）で、mip i の知覚の粗さを i / 7 に割り当てる。DFG LUT は 128 × 128 の `R16G16_FLOAT`。キャプチャと プリフィルタのパスの GPU 時間（FR-DBG-03 の `--pass-timings`）を記録し、最後の人の確認で値を決める。理由: 値を変えるときに構造体の既定値だけを変えればよく、シェーダは mip の数を定数で受ける。
7. 自己解決（D-PH-31）: 画素を含む Reflection Probe の箱のうち、体積が最も小さい 1 つを使い、どの箱にも入らなければ環境キューブ（空）を使う。体積が同じなら Hierarchy の順で先のもの。選ぶ処理は `SelectReflectionProbe()` の 1 か所に置き、結果は「使うプローブの番号と重み」の形（今は重み 1 の 1 つ）で返す。理由: Unity の 2 つのブレンドを足すときも、返す数を 2 つにして重みを付けるだけで済む。
8. 自己解決（D-PH-31）: `test_sky` の 3 枚は同じ露出と照度にする。カメラは Camera の既定値（f/16、1/200 秒、ISO 200。FR-RND-02 の決めたこと）のまま、Directional Light の照度は 100000 lux（新しいシーンの太陽と同じ。FR-PRJ-04 の決めたこと）。理由: シーンで値を変えずに済み、太陽高度による空の明るさの違いがそのまま画像に出る。
9. 自己解決（D-PH-31）: 空に太陽の円盤を描く。角直径は固定値 0.53°（地球から見た太陽の平均）を `SkySettings::sun_angular_diameter_deg` の 1 か所に置き、Light には欄を足さない。円盤の放射輝度は、照度を円盤の立体角で割り、Transmittance LUT の透過率を掛ける（周辺減光は付けない）。理由: HDRP の Light の Angular Diameter を足すときは、`RenderLight` に値を足してこの設定の代わりに渡すだけで済む。
