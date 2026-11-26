# FR-PP-02 Bloom・レンズ系の効果

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01、D-PP-05、D-PP-07、§3.2）、D-VOL-12（Vector2）、D-TST-04、D-TST-11、[40_検証](../../仕様書/品質/40_検証.md) の「画素位置の計算」の行、[41_非機能](../../仕様書/品質/41_非機能.md)（NFR-08）、[coding-style](../../rules/coding-style.md) から作った。名前はこのまとまりの FR-PP-01（`AddPostProcessPasses`、`AddUberPass`、`AddFinalPass`、`PostProcess/Overrides/`、`Runtime/Shaders/PostProcess/`）と FR-VOL-04（`AddVolumePass<T>`）、06 の作業の計画（`GpuTestContext`、`RunComputeAndReadBack`、`GetTolerance`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: 効果ごとの画像テスト。

要件: Bloom、Vignette、Chromatic Aberration、Lens Distortion、Film Grain。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Bloom.h/.cpp` | `Bloom` | Threshold、Intensity、Scatter、Tint、Clamp、High Quality Filtering、Dirt Texture / Intensity と、URP 6.7 のドキュメントにあるほかの項目（段数の項目など）。`IsActive()` は URP と同じ（Intensity > 0） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Vignette.h/.cpp` | `Vignette` | Color、Center（`Vector2`。D-VOL-12）、Intensity、Smoothness、Rounded |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ChromaticAberration.h/.cpp` | `ChromaticAberration` | Intensity |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/LensDistortion.h/.cpp` | `LensDistortion` | Intensity、X / Y Multiplier、Center、Scale |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/FilmGrain.h/.cpp` | `FilmGrain`、`FilmGrainLookup` | Type（種類の名前は URP と同じ。enum の値は宣言の順に 0 から明示。D-ENG-62 (1)）、Intensity、Response、Texture（Custom のとき） |
| RenderPipeline | `RenderPipeline/PostProcess/BloomPass.h/.cpp` | `AddBloomPasses()` | しきい値の前処理、縮小の段、拡大の段（D-PP-01 の順で Uber の前）。段の数と縮小の倍率は URP と同じ決め方。中間のテクスチャは RenderGraph の一時リソース（`RenderGraphBuilder::Create`） |
| RenderPipeline | `RenderPipeline/PostProcess/PostProcessPass.cpp`（変える） | — | Bloom のスタブを `AddBloomPasses` に替える |
| RenderPipeline | `RenderPipeline/PostProcess/UberPass.h/.cpp`（変える） | `UberConstants` | Lens Distortion → Chromatic Aberration → Bloom 合成（+Dirt）→ Vignette のスタブを実装に替える（D-PP-01）。効かない効果は定数で飛ばす（Uber は 1 パスなので、パスの省略ではなく定数で切る） |
| RenderPipeline | `RenderPipeline/PostProcess/FinalPass.h/.cpp`（変える） | — | Film Grain のスタブを実装に替える（D-PP-01）。ノイズのずらしは、フレーム番号から決まる値にする（同じフレーム数なら同じ画像） |
| RenderPipeline | `RenderPipeline/PostProcess/FilmGrainTextures.h/.cpp` | `FilmGrainTextures` | 同梱したノイズテクスチャを Type ごとに読み込んで持つ（起動時に 1 回。読み込みは Asset。D-ENG-53 (2)） |
| Tools | `Tools/MakeFilmGrainTextures.ps1`（または同じ役の C# のコンソール） | — | Film Grain の Type ごとのノイズテクスチャを作る。Unity の資材は使わない（NFR-08）。作ったテクスチャは Git に入れ、NFR-08 の台帳に載せる。置き場所は決めたこと 4 |
| シェーダ | `Runtime/Shaders/PostProcess/Bloom.hlsl` | `PrefilterCS` などの入口（または `PSMain` の組） | しきい値、縮小、拡大。High Quality Filtering は URP と同じく拡大でバイキュービックを使う |
| シェーダ | `Runtime/Shaders/PostProcess/Uber.hlsl`、`Runtime/Shaders/PostProcess/Final.hlsl`（変える） | — | 各効果の式（URP と同じ式。出典をコメントに書く） |
| シェーダ | `Runtime/Shaders/PostProcess/LensDistortion.hlsli`、`LensDistortionReadback.hlsl` | `DistortUv`、`CSMain` | Uber とテストで同じ関数を使う。テスト用のシェーダは、UV の並びを `DistortUv` で変えてバッファに書く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/LensDistortionReference.h/.cpp` | `SDEngine::Tests::DistortUvReference()` | URP の Lens Distortion の式を CPU に書いたもの（出典をコメントに書く） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/LensDistortionTests.cpp` | — | 既知の点が移った先を GPU と CPU で求め、画素の差を測る（記録だけ。D-PP-07） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/LensEffectsActiveTests.cpp` | — | 5 つの効果ごとに、効果を 0 にした Profile で、その効果のパスが Render Graph に無いこと（Bloom。FR-VOL-04 の形）、Uber と Final の定数で切られること（ほかの 4 つ） |
| テストシーン | `Tests/Scenes/test_pp_bloom.scene`、`test_pp_vignette.scene`、`test_pp_chromatic_aberration.scene`、`test_pp_lens_distortion.scene`、`test_pp_film_grain.scene` と、それぞれの `.volumeprofile` | — | 受け入れ条件 1（FR-PP-01 で作った共通のシーンの Profile を替えたもの） |

- 項目の全部、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL をコードのコメントと報告に書く（§3.2 の注）。
- 各オーバーライドの `IsActive()` は URP と同じ条件にする（FR-VOL-04 の決めたことの 2）。別のパスを持つのは Bloom だけなので、パスの省略を Render Graph で確かめるのは Bloom。Uber と Final の中の効果は、定数で切ることを確かめる。
- 毎フレームのヒープ確保をしない（NFR-11、D-ENG-37）。Bloom の段の一時リソースは RenderGraph の中で使い回す。

### 手順

1. URP 6.7 のドキュメントから 5 つのオーバーライドの項目の一覧を作る。URP のシェーダで各効果の式と Bloom の段の決め方を確かめ、出典を書く。
2. 5 つのオーバーライドを作り、自己登録のマクロで登録する（カテゴリは Post-processing）。型情報と C# の生成物を作り直す。
3. `LensDistortionReference`、`LensDistortion.hlsli`、`LensDistortionReadback.hlsl` を作り、`LensDistortionTests` を通す（下の 1）。
4. `AddBloomPasses` と `Bloom.hlsl` を作り、`PostProcessPass` につなぐ。
5. Uber の 4 つの効果を実装に替える。
6. `Tools/` のスクリプトでノイズテクスチャを作って同梱し、`FilmGrainTextures` と Final の Film Grain を作る。
7. `LensEffectsActiveTests` を通す（下の 2）。テストを先に書く。
8. 5 つのテストシーンと Profile を作り、`--compare` で候補を作る。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/LensDistortionTests.cpp（40_検証 の「画素位置の計算」。記録だけ。D-PP-07）
TEST_CASE("lens distortion moves known points to where the CPU formula puts them")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const LensDistortionValues values = {.intensity = 0.5f, .x_multiplier = 1.0f, .y_multiplier = 1.0f,
                                         .center = {0.5f, 0.5f}, .scale = 1.0f};
    const std::vector<SDEngine::Float2> points = MakeDistortionTestPoints();  // 中心、縁、四隅の近く
    const std::vector<SDEngine::Float2> gpu_uvs = RunComputeAndReadBack<SDEngine::Float2>(gpu, "PostProcess/LensDistortionReadback.hlsl", points, values);
    float max_pixels = 0.0f;
    for (const auto& [point, gpu_uv] : std::views::zip(points, gpu_uvs))
    {
        const SDEngine::Float2 cpu_uv = DistortUvReference(point, values);
        max_pixels = std::max(max_pixels, Length((gpu_uv - cpu_uv) * SDEngine::Float2{1920.0f, 1080.0f}));
    }
    LogInfo("lens distortion max position error: {} px (1920x1080)", max_pixels);  // 合否に使わない
    CHECK(gpu.GetDebugMessageCount() == 0);
}

// Tests/Runtime.Tests/RenderPipeline/LensEffectsActiveTests.cpp
TEST_CASE("bloom with zero intensity adds no bloom passes to the render graph")
{
    // Bloom の Intensity = 0 の Profile で 1 フレームを組み立て、CaptureSnapshot() に Bloom のパスの名前が無い
}

TEST_CASE("uber constants turn off lens effects that are not active")
{
    // Vignette の Intensity = 0、Chromatic Aberration の Intensity = 0、Lens Distortion の Intensity = 0 と
    // Film Grain の Intensity = 0 のとき、UberConstants と FinalConstants のその効果の有効の印が 0
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 効果ごとの画像テスト | ヘッドレス実行（FR-TST-01）で 5 つの `test_pp_<effect>` を描き、`--compare Tests/Images/test_pp_<effect>.png --debug-layer --gpu-validation` で候補と比べる（D-TST-04 の画像テストの行。承認前は候補との差。U-03-4）。Film Grain のずらしはフレーム番号から決まるので、同じフレーム数なら同じ画像になる | `Build/test-results.txt` の L2 の 5 行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の暫定値の行）画素位置の計算（Lens Distortion） | `LensDistortionTests`: 移った先の誤差を測ってログに書く。合否には使わない（D-PP-07） | `Build/test-log.txt` の測定値 |
| （関連）効果を切ったとき | `LensEffectsActiveTests` | `Build/test-log.txt` の doctest の結果 |
| （関連）決定性 | `RunTests.bat` の決定性の検査（NFR-03）で `test_pp_film_grain` の 2 回の差が 0 | `Build/test-results.txt` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11）、同梱物の台帳（NFR-08） | `Tests\RunTests.bat Debug` と `Release`。ノイズテクスチャが NFR-08 の台帳にあること | `Build/test-results.txt`、台帳の行 |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- URP 6.7 の Bloom の項目（段数を決める項目の名前と既定値）と、段の数の決め方（解像度から求める式）。
- URP の Film Grain の Type ごとのテクスチャの大きさとタイルの仕方。作るノイズテクスチャの大きさを合わせる（見た目は URP と同じでなくてよい。NFR-08 で写せないため）。
- Chromatic Aberration で URP がスペクトルのテクスチャを使うか。使うなら、そのテクスチャも `Tools/` のスクリプトで作る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Film Grain のノイズテクスチャは、作るスクリプトを `Tools/` に置き、作ったテクスチャを同梱する（Unity の資材は使わない。NFR-08）。種類の名前は URP と同じにする。
2. 40_検証 の暫定値の行「画素位置の計算」の Lens Distortion の分は、既知の点の移った先を CPU の式と比べて測り、値を記録する。合否には使わない（D-PP-07）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: Dirt のテスト用のテクスチャも、Film Grain と同じ `Tools/MakeFilmGrainTextures.ps1`（作るテクスチャの表に 1 行足す）で作り、`.meta` と一緒に `Tests/Data/PostProcess/` に置いて Git に入れる（ランタイムには同梱しない）。`test_pp_bloom` の Profile の Dirt Texture と Dirt Intensity に入れ、1 枚の画像で確かめる。理由: Unity の資材を使わず（NFR-08）、テクスチャを足すときも同じスクリプトの表に足すだけで済む。
4. 自己解決（D-PH-31）: ランタイムに同梱するデータは `Runtime/Resources/` に置き（Film Grain は `Runtime/Resources/PostProcess/FilmGrain/`）、シェーダと同じくビルドで `Build/bin/<構成>/Resources/` にコピーする。Runtime.exe は、開発中はシェーダと同じく元のフォルダを読む（D-ENG-57 と同じ形。場所はビルドのときに渡す）。置き場所を引く関数は `Core` の 1 つ（`GetResourceDirectory()`）にまとめる。理由: シェーダと同じ流れに乗り、同梱するデータが増えても置く場所が 1 つに決まる。
