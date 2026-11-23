# FR-PP-01 PP パイプラインの骨格と基本トーンマップ

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01〜03、D-PP-06、§3.1、§3.2）、D-ENG-52、D-ENG-59、D-ENG-61、D-ENG-62、D-TST-09、D-TST-11、D-TST-12、D-PH-21、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Default Profile の置き場所と中身）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表と §3.8 の `test_pp_<effect>`、[coding-style](../../rules/coding-style.md) から作った。名前は 06 の作業の計画（`DeferredRenderer`、`RenderView`、`TonemapPass`、`PbrNeutral.hlsli`、`Exposure.h` の `ComputeEv100`、`GpuTestContext`、`RunComputeAndReadBack`、`GetTolerance`、`ComputePipelineState`、`RenderPipelineAsset`）と、03 の作業の計画（`VolumeStack`、`VolumeComponent` の自己登録のマクロ）、このまとまりの FR-VOL-04（`AddVolumePass<T>`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: GPU で焼いた LUT が CPU 参照実装と一致する（≤ 2/255）。
2. 画像テスト。

要件: PP パイプラインの骨格（PostProcessPass、Uber / Final、効果ごとのスタブ）、LUT ビルダー（D-PP-02）、Tonemapping（全モードの enum を持ち、Neutral / ACES / PBR Neutral を実装）、Color Adjustments、White Balance、ディザ。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp`（足す） | `Texture::Create3D(Device&, width, height, depth, format, allow_unordered_access)`、`GetUavIndex()` | LUT の 3D テクスチャ（`R16G16B16A16_FLOAT`）。SRV と UAV を bindless に置き（FR-RHI-04、FR-RND-02 の `Buffer` の UAV と同じ形）、コンピュートで書いてピクセルシェーダで読む |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `CopyTextureToReadback()` の 3D 対応 | テストで LUT を読み戻す（FR-RHI-01 の `ReadbackBuffer` を 3D の全スライスに広げる） |
| RenderPipeline | `RenderPipeline/PostProcess/PostProcessPass.h/.cpp` | `SDEngine::RenderPipeline::AddPostProcessPasses(RenderGraph&, const VolumeStack&, PostProcessViewState&, const RenderView&, TextureHandle scene_color, TextureHandle output)` | パス 15（Post Process）。D-PP-01 の順に、効果ごとの関数を呼ぶ。まだ作っていない効果（Exposure、Depth of Field、Motion Blur、Panini Projection、Bloom、Screen Space Lens Flare、Uber の中の 4 つ、Film Grain）は、何もしない空の関数（スタブ）にし、関数の並びで順序を表す。効果のパスは `AddVolumePass<T>`（FR-VOL-04）で足す |
| RenderPipeline | `RenderPipeline/PostProcess/PostProcessViewState.h/.cpp` | `SDEngine::RenderPipeline::PostProcessViewState` | フレームをまたいで持つ、ビューごとの状態: `ColorGradingLut`。Exposure（FR-PP-03）の状態もここに足す。Game View（FR-GV-01）がビューごとに 1 つ持つ |
| RenderPipeline | `RenderPipeline/PostProcess/ColorGradingLut.h/.cpp` | `SDEngine::RenderPipeline::ColorGradingLut`、`AddColorGradingLutPass()` | LUT ビルダー（D-PP-02）。32³ の 3D テクスチャを持ち、`VolumeStack` のハッシュ（`Hash64`。Core）を前のフレームと比べ、変わったフレームだけ、コンピュートで White Balance から Tonemapping までを LogC 空間で焼くパスを足す。テクスチャは `ImportTexture` でグラフに取り込む |
| RenderPipeline | `RenderPipeline/PostProcess/ColorGradingParameters.h/.cpp` | `SDEngine::RenderPipeline::ColorGradingParameters`、`MakeColorGradingParameters(const VolumeStack&)` | LUT ビルダーに渡す定数（White Balance の係数行列、Color Adjustments の値、Tonemapping の Mode）。CPU 参照実装も同じ構造体を受ける。White Balance の係数行列は URP と同じ式で CPU で求める |
| RenderPipeline | `RenderPipeline/PostProcess/UberPass.h/.cpp` | `AddUberPass()` | Lens Distortion 〜 Vignette（スタブ）と、Color Grading LUT の適用（トーンマップ込み）。出力は `R16G16B16A16_FLOAT` の中間の描画先（Final のディザの前に 8 bit に丸めない） |
| RenderPipeline | `RenderPipeline/PostProcess/FinalPass.h/.cpp` | `AddFinalPass()` | Film Grain（スタブ）、ディザ、出力エンコード（sRGB。PQ / scRGB は FR-PP-07）。出力は `R8G8B8A8_UNORM_SRGB` の描画先（FR-RND-02 の暫定のパスと同じ） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Tonemapping.h/.cpp` | `SDEngine::RenderPipeline::Tonemapping`、`TonemappingMode` | Mode の enum は D-PP-03 の 6 つ。値は宣言の順に 0 から明示し、振り直さない: None 0、Neutral 1、ACES 2、ACES 2.0 3、AgX 4、PBR Neutral 5（D-ENG-62 (1)）。Neutral / ACES / PBR Neutral を実装する。ACES 2.0 と AgX は FR-PP-07 まで None と同じに扱い、`LogWarning` で「未実装」を 1 回出す。HDR 出力の項目（Paper White、Min / Max Nits）は値を持つだけ（FR-PP-07）。`IsActive()` は Mode が None でないとき（URP と同じ） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ColorAdjustments.h/.cpp` | `ColorAdjustments` | Post Exposure、Contrast、Color Filter、Hue Shift、Saturation。全項目と既定値と範囲は URP 6.7 のドキュメントから（下の注） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/WhiteBalance.h/.cpp` | `WhiteBalance` | Temperature、Tint |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（変える） | — | `AddTonemapPass`（FR-RND-02）の呼び出しを `AddPostProcessPasses` に替える。`TonemapPass.h/.cpp` と `Tonemap.hlsl` は消す（D-PP-06 の「置き換える」） |
| RenderPipeline | `RenderPipeline/RenderPipelineAsset.cpp`（変える）、Default Profile のファイル | — | Default Profile に Tonemapping（Mode = PBR Neutral）を入れる（[13_Volume](../../仕様書/描画/13_Volume.md) §3.2）。Exposure は FR-PP-03 で足す。ファイルの置き場所は決めたこと 7 |
| シェーダ | `Runtime/Shaders/PostProcess/ColorGradingLut.hlsl` | `CSMain` | LUT の 1 テクセルの LogC の座標をリニアに戻し、White Balance → Color Adjustments → Tonemapping の順（§3.1 で確かめた URP の順。手順 1）で変えて書く |
| シェーダ | `Runtime/Shaders/PostProcess/Uber.hlsl`、`Final.hlsl` | `VSMain`、`PSMain` | フルスクリーンの三角形（FR-RND-02 の `Tonemap.hlsl` と同じ形） |
| シェーダ | `Runtime/Shaders/PostProcess/Tonemapping.hlsli` | `NeutralTonemap`、`AcesTonemap` | URP と同じ式。PBR Neutral は既存の `Runtime/Shaders/PbrNeutral.hlsli`（FR-RND-02）を include する |
| シェーダ | `Runtime/Shaders/PostProcess/ColorSpace.hlsli` | `LinearToLogC`、`LogCToLinear`、`LinearToSrgb` ほか | LogC（URP と同じ定数）と色空間の変換 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.h/.cpp` | `SDEngine::Tests::BuildColorGradingLutReference(const ColorGradingParameters&, uint32_t size)` | LUT ビルダーの CPU 参照実装（テストの期待値）。Neutral と ACES は URP のシェーダの式に合わせる。コードは写さず、式の出典（URP のファイルと版、ACES の元の公開実装）をコメントに書く。PBR Neutral は FR-RND-02 の `PbrNeutralReference` を使う |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutTests.cpp` | — | 受け入れ条件 1 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/TonemappingModeTests.cpp` | — | ACES 2.0 と AgX が None と同じ LUT になり、警告が 1 回だけ出ること。Mode の整数の値。`IsActive()` が false のときパスが入らないこと（FR-VOL-04 の形） |
| テストシーン | `Tests/Scenes/test_pp_tonemapping.scene`、`test_pp_color_adjustments.scene`、`test_pp_white_balance.scene` と、それぞれの `.volumeprofile`（D-TST-09、D-ENG-59） | — | 受け入れ条件 2。全効果で共通の小さなシーン（色の帯と明るさの段階が並ぶ面、球、床、Directional Light、固定露出。[40_検証](../../仕様書/品質/40_検証.md) §3.8）を 1 つ作り、効果ごとに Global Volume の Profile だけを替える。FR-PP-02〜07 も同じものを使う |

- パラメータの全項目、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL をコードのコメントと報告に書く（§3.2 の注）。
- LUT の中の効果の順序は、着手の最初に URP の LUT ビルダー（`LutBuilderHdr`）のソースで確かめ、順序と出典（ファイルと版）を報告に書く。仕様書 [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §3.1 への書き足しは進める役が行う（仕様書の書き換えは Claude Code。D-PH-21）。
- `VolumeStack` のハッシュは D-PP-02 のとおり VolumeStack 全体で求める。毎フレーム求めるので、ヒープを確保しない（D-ENG-37）。
- Volume の置き場所は D-ENG-52 の (2)、シェーダの置き場所は D-ENG-52 の (5)（`Runtime/Shaders/`）。
- 毎フレームのヒープ確保をしない（NFR-11、D-ENG-37）。パスの `execute` のキャプチャは `PassFunction` の上限（FR-RG-01）に収める。

### 手順

1. URP の `LutBuilderHdr` のソースで、LUT の中の順序と、White Balance、Color Adjustments、Neutral、ACES の式を確かめる。URP 6.7 のドキュメントから 3 つのオーバーライドの項目の一覧を作る。
2. `Tonemapping`、`ColorAdjustments`、`WhiteBalance` を作り、自己登録のマクロで登録する（Add Override のカテゴリは Post-processing。D-VOL-10）。型情報（`schema.json`）と C# の生成物を作り直す。
3. `ColorSpace.hlsli` と `ColorGradingParameters` と `BuildColorGradingLutReference` を作る。
4. RenderHardwareInterface に 3D テクスチャと、その UAV と読み戻しを足す。
5. `ColorGradingLut` と `ColorGradingLut.hlsl` を作り、`ColorGradingLutTests` を通す（下の 1）。テストを先に書く。
6. `TonemappingModeTests` を通す（下の 2）。
7. `UberPass`、`FinalPass`、`PostProcessPass`、`PostProcessViewState` を作り、`DeferredRenderer` の `AddTonemapPass` を置き換える。露出の掛け方は決めたこと 4、ディザは決めたこと 6。
8. Default Profile に Tonemapping（PBR Neutral）を入れる（決めたこと 7）。
9. 3 つのテストシーンと Profile を作り、`Runtime.exe --scene test_pp_tonemapping --compare Tests/Images/test_pp_tonemapping.png --debug-layer --gpu-validation` で候補を作る（候補が無いときは書いて承認待ちに数える。FR-TST-01）。
10. 前のテストシーンの候補画像が変わるので、D-TST-12 のとおりに扱う（下の動作検証の表）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/ColorGradingLutTests.cpp（受け入れ条件 1）
TEST_CASE("the color grading LUT baked on the GPU matches the CPU reference within 2/255")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    for (const ColorGradingParameters& parameters : MakeColorGradingCases())
    {
        // Tonemapping の 3 モード × Color Adjustments と White Balance の既定値と端の値の組み合わせ
        const std::vector<SDEngine::Float4> gpu_lut = BakeColorGradingLutAndReadBack(gpu, parameters);  // 32³
        const std::vector<SDEngine::Float4> cpu_lut = BuildColorGradingLutReference(parameters, 32);
        REQUIRE(gpu_lut.size() == cpu_lut.size());
        float max_error = 0.0f;
        for (const auto& [gpu_value, cpu_value] : std::views::zip(gpu_lut, cpu_lut))
        {
            max_error = std::max(max_error, MaxChannelDifference(gpu_value, cpu_value));
        }
        LogInfo("color grading LUT {}: max error {}", parameters.name, max_error);
        CHECK(max_error <= GetTolerance("color_grading_lut"));  // 2/255
    }
    CHECK(gpu.GetDebugMessageCount() == 0);
}

// Tests/Runtime.Tests/RenderPipeline/TonemappingModeTests.cpp
TEST_CASE("Tonemapping mode values follow the declaration order of D-PP-03")
{
    CHECK(static_cast<int32_t>(TonemappingMode::None) == 0);
    CHECK(static_cast<int32_t>(TonemappingMode::PbrNeutral) == 5);
}

TEST_CASE("ACES 2.0 and AgX bake the same LUT as None and warn once until FR-PP-07")
{
    // ACES 2.0 で 2 フレーム焼く。LUT が None と一致し、警告の数が 1
}

TEST_CASE("the LUT is rebuilt only when the volume stack hash changes")
{
    // 同じ VolumeStack で 2 フレーム組み立てると、2 フレーム目に LUT のパスが無い。値を変えるとある
}
```

- 比較は 8 bit に丸める前の値で行う（≤ 2/255 は `float` の差で判定する。FR-RND-02 と同じ）。
- `BakeColorGradingLutAndReadBack` は、`AddColorGradingLutPass` だけを足したグラフを実行して 3D テクスチャを読み戻す、このファイルの中の関数。
- 許容値は `Tests/tolerances.json`（FR-TST-05）に名前を付けて足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. LUT が CPU 参照実装と ≤ 2/255 | `ColorGradingLutTests`（doctest の GPU のテスト。D-TST-11）: Tonemapping の 3 モード、Color Adjustments と White Balance の値を変えた組み合わせで 32³ の LUT を焼いて読み戻し、各チャンネルを比べる | `Build/test-log.txt` の組み合わせごとの最大誤差と doctest の結果 |
| 2. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_pp_tonemapping`、`test_pp_color_adjustments`、`test_pp_white_balance` を描き、`--compare` で候補と比べる（D-TST-04 の画像テストの行。承認前は候補との差。U-03-4） | `Build/test-results.txt` の L2 の 3 行、`Tests/Images/manifest.json` の候補 |
| （関連）未実装のモード | `TonemappingModeTests`: ACES 2.0 と AgX を選んだとき、None と同じ LUT になり、警告が 1 回だけ出る | `Build/test-log.txt` の doctest の結果 |
| （関連）PBR Neutral | 「固定露出と暫定トーンマップ」（FR-RND-02）の `PbrNeutralTests`（公式サンプル実装との一致 ≤ 2/255）が、関数を LUT から使う形にしたあとも通る | `Build/test-results.txt` |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (2)（切れない）: 暫定トーンマップ（FR-RND-02）を LUT に移し、Final のディザと出力エンコードを足すので、06〜08 のテストシーンの候補で差が出たものは、未承認（`approved: false`）のものに限って作り直してよい。作り直したら、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く。承認済みの golden は書き換えない | 変更履歴の行、`Tests/Images/manifest.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- 無効な効果のパス省略（FR-VOL-04。`AddVolumePass<T>`）、Volume のコア（FR-VOL-01）、Volume Profile の保存と読み込み（FR-VOL-02）
- 固定露出と暫定トーンマップ（FR-RND-02。`PbrNeutral.hlsli`、コンピュートの PSO と UAV）、Deferred 描画の骨格（FR-RND-01）
- Render Pipeline Asset の Inspector（FR-INS-09。Default Volume Profile の欄）
- Render Graph のパス登録（FR-RG-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）、許容値と golden の変更履歴（FR-TST-05）

### 実装で確かめること

- URP の `LutBuilderHdr` の中の順序（White Balance → Channel Mixer → … → Tonemapping のどこに Color Adjustments の各項目が入るか）。Post Exposure は URP では LUT の外（Uber で掛ける）なので、その位置も確かめて同じにする。
- LogC の定数と、LUT の入力の範囲（URP の `_Lut_Params`）。LUT の外の明るさでの切り詰めが URP と同じになること。
- ディザを `R8G8B8A8_UNORM_SRGB` の描画先に書くとき、ノイズを sRGB の空間で足す必要があるか（ハードウェアの sRGB 変換の前の値に足すと、暗い所でノイズの幅が変わる）。URP の Final の書き方を確かめて合わせる。
- VolumeStack 全体のハッシュを毎フレーム求める時間（全パラメータを `Hash64` に通す）。目立つなら、LUT に関わる型だけを求める形を進める役に報告する（D-PP-02 の書き方を変えるため）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_pp_<effect>` は、全効果で共通の小さなシーン（色の帯と明るさの段階が並ぶ面、球、床、Directional Light、固定露出）を 1 つ作り、効果ごとに Global Volume の Profile だけを替える。FR-PP-02〜07 も同じものを使う。細かい中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。
2. ACES 2.0 と AgX は、FR-PP-07 までは None と同じに扱い、Console に「未実装」の警告を 1 回出す。
3. Neutral と ACES の CPU 参照実装は URP のシェーダの式に合わせる。コードは写さず、式の出典（URP のファイルと版、ACES の元の公開実装）を参照実装のコメントに書く。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: Exposure（FR-PP-03）ができるまでは、Uber で LUT を引く前に、固定露出と暫定トーンマップ（FR-RND-02）と同じ `ComputeExposureFromEv100(ComputeEv100(...))` の露出（メインの描くカメラの物理値から）を掛ける。掛ける処理は Uber の 1 つの関数 `ApplyTemporaryExposure()` に置き、FR-PP-03 でプリエクスポージャに移すときに外す（FR-PP-03 の作るファイルとクラスに書いてある）。理由: 前のテストシーンの明るさを変えず（D-TST-12 の (1)）、外すのが 1 か所で済む。
5. 決まっていた（根拠: D-PP-02 は Color Grading を「LogC 空間の 32³ の 3D LUT」と決めている）: Grading Mode は HDR、LUT Size は 32 に固定する。Render Pipeline Asset（FR-INS-09）の Grading Mode と LUT Size の欄は値を持つだけにし、HDR と 32 でないときは `LogWarning` で 1 回知らせる（警告の出し方は自己解決（D-PH-31）。理由: Asset の値を読む場所が 1 か所に決まっていれば、LDR や別の大きさを作るときもそこから広げられる）。
6. 自己解決（D-PH-31）: ディザは Unity と同じく Camera の Dithering（bool。既定 off。型情報の名前は Unity の Camera のシリアライズ名から `m_` を除いたもの。D-ENG-61 (7)）で切り替え、`test_pp_*` のカメラでは on にする。ノイズは、テクスチャを使わず、画素の位置とフレーム番号から決まる式（Interleaved Gradient Noise）で作る（決定的なパスのため）。Camera の欄は、作るときに [25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-03 に足す（仕様書を先に直す）。ノイズの式は `Dither.hlsli` の 1 つの関数に置く。理由: Unity のシーンの値を写せ、ブルーノイズに替えるときも関数 1 つの差し替えで済む。
7. 決まっていた（根拠: Render Pipeline Asset の Inspector（FR-INS-09）の決めたこと 6。D-PH-31）: Default Profile は `Assets/Settings/DefaultVolumeProfile.volumeprofile` で、Render Pipeline Asset の Default Volume Profile の既定の参照先になる。FR-INS-09 では空の Profile で作ってあり、この要件で Tonemapping（Mode = PBR Neutral）を足す。Exposure は FR-PP-03 で足す。
8. 決まっていた（根拠: Deferred 描画の骨格（FR-RND-01）の決めたこと 7。D-PH-31）: テストシーンが指す `.volumeprofile` は、`.meta` と一緒に共有のテスト用データの置き場所（D-TST-09）の `Tests/Data/VolumeProfile/` に、シーンと同じ名前（`test_pp_<effect>.volumeprofile`）で置く。ランタイムは `--asset-root Tests/Data` で読む。
