# FR-RND-02 固定露出と暫定トーンマップ

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-03 の注（Camera の絞り・シャッター速度・ISO）、D-PP-06（PBR Neutral の前倒し）、D-CNV-04（物理単位 ＋ EV100 ＋ プリエクスポージャ）、D-TST-04、D-TST-11、D-TST-12、D-ENG-52（シェーダの置き場所）、[coding-style](../../rules/coding-style.md) から作った。Camera のコンポーネントの名前は「基本コンポーネントの Inspector 表示」（FR-INS-05）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

確定: PBR Neutral が公式サンプル実装と一致する（≤ 2/255。D-TST-04）。EV100 から露出係数を求める CPU の式と、GPU から読み戻した値が、相対誤差 ≤ 1e-5 で一致する（float の同じ式なので値を絞れる）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Camera.h`（足す） | `SDEngine::Scene::Camera` | FR-INS-05 で作った Camera に、絞り N、シャッター速度 t [s]、ISO S の 3 つのフィールドを足す。型情報の名前は Unity の Physical Camera のシリアライズ名から `m_` を除いたもの（D-ENG-61 (7)。「実装で確かめること」）。既定値は f/16、1/200 s、ISO 200（決めたこと 4）。Exposure のオーバーライド（FR-PP-03）ができたら、その Physical Camera モードに移す |
| RenderPipeline | `RenderPipeline/RenderScene.h`（足す） | `RenderCamera::aperture`、`shutter_speed`、`iso` | `RenderExtractSystem`（FR-ECS-04）が Camera から写す |
| RenderPipeline | `RenderPipeline/Exposure.h/.cpp` | `SDEngine::RenderPipeline::ComputeEv100(aperture, shutter_speed, iso)`、`ComputeExposureFromEv100(ev100)` | EV100 = log2(N² / t × 100 / S)、露出係数 = 1 / (1.2 × 2^EV100)（HDRP と Frostbite の式）。`float` で、HLSL と同じ順で計算する |
| RenderPipeline | `RenderPipeline/Passes/TonemapPass.h/.cpp` | `SDEngine::RenderPipeline::AddTonemapPass()` | パス表（D-RND-01）の 15「Post Process」の位置に置く暫定のパス。Scene Color（HDR）に固定露出を掛け、PBR Neutral で変換して出力（`R8G8B8A8_UNORM_SRGB` の描画先）に書く。露出はこのパスで掛け、プリエクスポージャは FR-PP-03 で入れる。「PP パイプラインの骨格と基本トーンマップ」（FR-PP-01）ができたら、その Tonemapping に置き換える（D-PP-06） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（足す） | — | Deferred Lighting のあとに `AddTonemapPass` を登録する |
| RenderHardwareInterface | `RenderHardwareInterface/PipelineState.h/.cpp`（足す） | `SDEngine::RenderHardwareInterface::ComputePipelineState` | コンピュートの PSO。ルートシグネチャはグラフィックスと同じグローバル bindless のもの（D-ENG-03）。`PipelineCache`（FR-RHI-05）に載せる |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `SetComputePipeline()`、`SetComputeRootConstants()`、`Dispatch(x, y, z)`、`CopyBufferToReadback()` | コンピュートの実行と、バッファの読み戻し（FR-RHI-01 の `ReadbackBuffer` をバッファにも使えるようにする） |
| RenderHardwareInterface | `RenderHardwareInterface/Buffer.h/.cpp`（足す） | `BufferDesc::allow_unordered_access`、`GetUavIndex()` | UAV を作り、bindless の番号を返す（FR-RHI-04 の SRV と同じ形） |
| シェーダ | `Runtime/Shaders/PbrNeutral.hlsli` | `PbrNeutralToneMapping(float3 color)` | Khronos PBR Neutral。FR-PP-01 の Tonemapping でも同じ関数を使う。写した元（KhronosGroup/ToneMapping）の取得日とコミットをコメントに書く |
| シェーダ | `Runtime/Shaders/Exposure.hlsli` | `ComputeEv100`、`ComputeExposureFromEv100` | CPU と同じ式 |
| シェーダ | `Runtime/Shaders/Tonemap.hlsl` | `VSMain`、`PSMain` | `SV_VertexID` のフルスクリーンの三角形で、露出と PBR Neutral を掛ける |
| シェーダ | `Runtime/Shaders/ToneMapTest.hlsl` | `CSMain` | テスト用。入力の色の並び（構造化バッファ）を `PbrNeutralToneMapping` で変えて書く |
| シェーダ | `Runtime/Shaders/ExposureReadback.hlsl` | `CSMain` | テスト用。(N, t, S) の並びから GPU で露出係数を求めてバッファに書く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PbrNeutralReference.h/.cpp` | `SDEngine::Tests::PbrNeutralReference(Float3)` | KhronosGroup/ToneMapping のサンプルの式を CPU に写した参照。写した元の取得日とコミットをコメントに書く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PbrNeutralTests.cpp` | — | 受け入れ条件 1 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ExposureTests.cpp` | — | 受け入れ条件 2 と、CPU の式の既知の値 |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- Camera に足す 3 つの値は、基本コンポーネントの Inspector 表示（FR-INS-05）の Camera の行にも出る（型情報からの自動表示）。並びは S-03 の注のとおり、FR-INS-05 の UI テストの期待に足す。
- 受け入れ条件 1 の比較は、8bit に丸める前の値で行う（≤ 2/255 は `float` の差で判定する）。

### 手順

1. `Exposure.h/.cpp` を作る。CPU の既知の値のテストを先に書く（下の 1）。
2. RenderHardwareInterface に `ComputePipelineState`、`Dispatch`、バッファの UAV と読み戻しを足す（このまとまりで最初にコンピュートを使う要件。クラスタードライト（FR-RND-03）が広げる）。
3. `ExposureReadback.hlsl` と `ExposureTests` の GPU の比較を通す（下の 2）。
4. `PbrNeutralReference` を写し、`PbrNeutral.hlsli`、`ToneMapTest.hlsl`、`PbrNeutralTests` を通す（下の 3）。
5. `Scene::Camera` に 3 つのフィールドを足し、型情報（`schema.json`）と C# の生成物を作り直す。`RenderCamera` に写す。FR-INS-05 の UI テストの期待に 3 行を足す。
6. `TonemapPass` と `Tonemap.hlsl` を作り、`DeferredRenderer` に登録する。
7. 前のテストシーンの候補画像が変わるので、D-TST-12 のとおりに扱う（下の動作検証の表）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/ExposureTests.cpp
TEST_CASE("EV100 and exposure follow the HDRP formula for known values")
{
    using namespace SDEngine::RenderPipeline;
    CHECK(ComputeEv100(16.0f, 0.01f, 100.0f) == doctest::Approx(std::log2(16.0f * 16.0f / 0.01f)));
    CHECK(ComputeExposureFromEv100(0.0f) == doctest::Approx(1.0f / 1.2f));
}

TEST_CASE("exposure from EV100 on the GPU matches the CPU within relative 1e-5")  // 受け入れ条件 2
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<PhysicalCameraValues> inputs = MakeExposureSweep();  // N 1.4〜22、t 1/8000〜1 s、ISO 50〜6400 の格子
    const std::vector<float> gpu_values = RunComputeAndReadBack<float>(gpu, "ExposureReadback.hlsl", inputs);
    float max_relative_error = 0.0f;
    for (const auto& [input, gpu_value] : std::views::zip(inputs, gpu_values))
    {
        const float cpu_value = ComputeExposureFromEv100(ComputeEv100(input.aperture, input.shutter_speed, input.iso));
        max_relative_error = std::max(max_relative_error, std::abs(gpu_value - cpu_value) / cpu_value);
    }
    LogInfo("exposure max relative error: {:e}", max_relative_error);
    CHECK(max_relative_error <= GetTolerance("exposure_ev100_gpu_cpu"));  // 1e-5
}

// Tests/Runtime.Tests/RenderPipeline/PbrNeutralTests.cpp（受け入れ条件 1）
TEST_CASE("PBR Neutral on the GPU matches the Khronos sample within 2/255")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<SDEngine::Float3> inputs = MakeHdrSweep();  // 0 から 64 まで、灰と原色と彩度の高い色
    const std::vector<SDEngine::Float3> gpu_values = RunComputeAndReadBack<SDEngine::Float3>(gpu, "ToneMapTest.hlsl", inputs);
    float max_error = 0.0f;
    for (const auto& [input, gpu_value] : std::views::zip(inputs, gpu_values))
    {
        max_error = std::max(max_error, MaxChannelDifference(gpu_value, PbrNeutralReference(input)));
    }
    LogInfo("PBR Neutral max error: {}", max_error);
    CHECK(max_error <= GetTolerance("pbr_neutral"));  // 2/255
}
```

- `GpuTestContext` と `RunComputeAndReadBack` は `Tests/Runtime.Tests/Common/` に置き、後の要件（FR-RND-03 など）も使う。
- 許容値は `Tests/tolerances.json`（FR-TST-05）に名前を付けて足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| PBR Neutral が公式サンプル実装と一致（≤ 2/255） | `PbrNeutralTests`（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の最大誤差 |
| EV100 の露出係数が CPU と GPU で相対誤差 ≤ 1e-5 | `ExposureTests`（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の最大の相対誤差 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (2)（切れない）: 出力の変え方が変わるので、`test_furnace`、`test_sponza`、`test_primitives` など、Deferred で描くシーンの未承認の候補を作り直し、変更履歴（40_検証 §3.9）に書く | `Tests/Images/manifest.json`、40_検証 §3.9 の行 |
| （補助）Camera の 3 つの値が Inspector に出る | FR-INS-05 の UI テスト（`BasicComponentsTests`）に足した期待 | `Build/test-results.txt` の UI 自動化の行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）
- C++ の単体テスト（FR-TST-02）、許容値と golden の変更履歴（FR-TST-05 の `tolerances.json`）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera の行）

### 実装で確かめること

- KhronosGroup/ToneMapping の PBR Neutral のサンプルの式（`startCompression`、`desaturation` の定数）。写すときに取得日とコミットを記録する。
- Camera の 3 つのフィールドの型情報の名前。D-ENG-61 (7)（Unity のシリアライズ名から `m_` を除く）に従い、Unity の Camera の Physical Camera の絞り、シャッター速度、ISO のシリアライズ名を Unity のファイルで確かめて付ける（手順は決めたこと 5）。
- `log2` と `exp2` の GPU と CPU の差で、相対誤差 1e-5 に入るか。入らないときは、許容値を変えずに、式の順（`exp2(-ev100)` の形など）を CPU と GPU でそろえる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Exposure のオーバーライド（FR-PP-03）ができるまでは、Camera コンポーネントに絞り・シャッター速度・ISO を持たせる。EV100 = log2(N² / t × 100 / S)、露出係数 = 1 / (1.2 × 2^EV100)（HDRP と Frostbite の式）。FR-PP-03 で Exposure の Physical Camera モードに移す。
2. 露出は暫定のトーンマップのパスで掛ける。プリエクスポージャは FR-PP-03 で入れる。
3. 比べる参照は、KhronosGroup/ToneMapping のサンプルの式を、取得した日付とコミットを記録して CPU に写す。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 既定値は Unity の Physical Camera の既定と同じ、絞り f/16、シャッター速度 1/200 s（0.005）、ISO 200（EV100 ≈ 14.6。晴れた日の屋外の明るさ）。値は `Scene::Camera` のフィールドの初期値の 1 か所に置き、型情報の既定値もそこから作る。放射輝度 1 の一様な環境で描く `test_furnace` のように、この既定では暗くなりすぎるテストシーンは、シーンのカメラに EV100 0 になる値（f/1、1 s、ISO 100）を書く。ほかの前のテストシーンの明るさは、作り直した候補（D-TST-12 の (2)）を最後の人の確認で見て決める。理由: Unity と同じ値で分かりやすく、変えるときも初期値 1 か所と候補の作り直しで済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

5. 作業の計画の「Unity のファイルで確かめる」（この要件、FR-RND-03、FR-RND-04、FR-INS-08、FR-PRJ-04、FR-LGT-01 ほか）は、次の 1 つの手順で行う。(1) docs（決定記録、仕様書、作業の計画）に名前と値が書いてある所は、それを正とし、Unity のファイルで確かめ直さない。(2) docs に無い名前と値は、この PC に入っている Unity 6000.6.10f1 のインストール先（既定は `C:/Program Files/Unity/Hub/Editor/6000.6.10f1/Editor/Data/Resources/PackageManager/`）のファイルを読んで確かめる。Unity は起動せず、プロジェクトも作らない（ライセンスとエディタの起動に頼らない）。読むファイル: シーンの Camera、Light、RenderSettings は、URP の空のテンプレート `ProjectTemplates/com.unity.template.urp-blank-*.tgz` の `package/ProjectData~/Assets/Scenes/SampleScene.unity`（`Build/` の下に展開して読む）。新しいシーンの中身は URP のシーンの雛形 `BuiltInPackages/com.unity.render-pipelines.universal/Editor/SceneTemplates/Basic.unity`。URP の Lit の既定値は同じパッケージの `Shaders/Lit.shader`。HDRP の項目は `BuiltInPackages/com.unity.render-pipelines.high-definition/`。確かめた版とファイルの場所をコードのコメントに書き、Unity のファイルはリポジトリに写さない。(3) ファイルが無い、項目が見つからないなど、確かめられないときは、止めずに docs の値（docs に無ければ Unity のドキュメントにある名前と値）で進め、確かめられなかった項目と使った値を、要件の報告に「Unity のファイルで未確認」として書く。理由: CLI だけで読め、新しく作るもの（Unity のプロジェクト、スクリプト）が無く、確かめられないときも作業が止まらない。
