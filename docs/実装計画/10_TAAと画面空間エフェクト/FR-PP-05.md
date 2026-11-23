# FR-PP-05 被写界深度とモーションブラー

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、§3.1 の D-PP-01 の順、§3.2 の表と注、D-PP-05、D-PP-07、Q-ANIM-05）、[13_Volume](../../仕様書/描画/13_Volume.md)（オーバーライドの置き場所。D-ENG-52 の (2)）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表（画素位置の計算）と §3.8 の `test_pp_<effect>`、`test_pp_motion_blur_objects`、決定記録（D-ENG-62、D-TST-09、D-TST-11、D-TST-12）、[coding-style](../../rules/coding-style.md) から作った。名前は 09 の作業の計画（`PostProcessPass`、`Overrides/`、`UberPass`、`test_pp_<effect>` の共通のシーン）、この まとまりの FR-RND-06（`TemporalAntiAliasingPass`、`FrameConstants` のジッタを除いた行列）、07 の FR-ANIM-02 と FR-ANIM-03（`--animation-time`、`SkinnedVertexHistory`、`test_animation_pose`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。

要件: Depth of Field（Gaussian / Bokeh）、Motion Blur、Panini Projection。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/DepthOfField.h/.cpp` | `SDEngine::RenderPipeline::DepthOfField`、`DepthOfFieldMode` | Mode（Off / Gaussian / Bokeh。整数は URP の宣言の順に 0 から明示する。D-ENG-62 (1)）、Gaussian の Start / End / Max Radius / High Quality Sampling、Bokeh の Focus Distance / Focal Length / Aperture / Blade Count / Blade Curvature / Blade Rotation。全項目、既定値、範囲は URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。`IsActive()` は URP と同じ（Mode が Off でない） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/MotionBlur.h/.cpp` | `SDEngine::RenderPipeline::MotionBlur`、`MotionBlurMode`、`MotionBlurQuality` | Mode（Camera Only / Camera and Objects）、Quality（Low / Medium / High）、Intensity、Clamp。`IsActive()` は Intensity > 0 |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/PaniniProjection.h/.cpp` | `SDEngine::RenderPipeline::PaniniProjection` | Distance、Crop to Fit。`IsActive()` は Distance > 0 |
| RenderPipeline | `RenderPipeline/PostProcess/DepthOfFieldPasses.h/.cpp` | `AddGaussianDepthOfFieldPasses`、`AddBokehDepthOfFieldPasses` | D-PP-01 の順で TAA / Upscale のあと。Gaussian は CoC（Start と End の間の線形）を求め、半解像度で縦横に分けたガウスのぼかしをして合成する。Bokeh は物理カメラの CoC（Focus Distance、Focal Length、Aperture）を求め、Blade Count と Blade Curvature の形のカーネルで集めて合成する。URP の `GaussianDepthOfField.shader`、`BokehDepthOfField.shader` と同じ段の分け方にする |
| RenderPipeline | `RenderPipeline/PostProcess/MotionBlurPass.h/.cpp` | `AddMotionBlurPass` | Camera Only は、深度と今と前のフレームのジッタを除いたビュー射影（`FrameConstants`。FR-RND-06）から画素の動きを求める。Camera and Objects は Motion Vectors（スキンメッシュは前フレームの変形後の頂点から書いたもの。Q-ANIM-05、FR-ANIM-03）を使う。Quality でサンプル数、Clamp で長さの上限、Intensity で長さの倍率 |
| RenderPipeline | `RenderPipeline/PostProcess/PaniniProjectionPass.h/.cpp` | `AddPaniniProjectionPass`、`PaniniProject(Float2 view_position, float distance, float scale)` | Motion Blur のあと、Bloom の前（D-PP-01）。UV を Panini の式でずらして引き直す。式は CPU と HLSL で同じ形にし（`PaniniProject` を `Runtime/Shaders/PostProcess/PaniniProjection.h` の共通ヘッダに置く。FR-TOON-04 の `MToonOutline.h` と同じ置き方）、テストの期待に使う |
| RenderPipeline（足す） | `RenderPipeline/PostProcess/PostProcessPass.cpp` | — | 3 つの効果のスタブ（FR-PP-01）を、上のパスの呼び出しに替える。`VolumeStack::IsActive<T>()` が false なら足さない（FR-VOL-04） |
| シェーダ | `Runtime/Shaders/PostProcess/`: `DepthOfFieldGaussian.hlsl`、`DepthOfFieldBokeh.hlsl`、`MotionBlur.hlsl`、`PaniniProjection.hlsl`、`PaniniProjection.h` | `CSMain`、`PSMain` | 各効果の式 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/PaniniProjectionTests.cpp` | — | Panini Projection で既知の点が移った先を、CPU の式と比べて測る（記録だけ。D-PP-07） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/DepthOfFieldMotionBlurPassSkipTests.cpp` | — | 3 つのオーバーライドを効かない値にしたとき、そのパスが Render Graph の出力（FR-RG-06）に無いこと（FR-VOL-04 の形） |
| テストシーン | `test_pp_depth_of_field_gaussian`、`test_pp_depth_of_field_bokeh`、`test_pp_motion_blur`、`test_pp_motion_blur_objects`、`test_pp_panini_projection`（`Tests/Scenes/`。D-TST-09、D-ENG-59） | — | 受け入れ条件 1。FR-PP-01 で決めた共通のシーンの Profile を替えたもの（Depth of Field は奥行きの差が要るので、共通のシーンの球と床の距離で前ぼけと後ぼけが出る焦点にする）。`test_pp_motion_blur` はカメラを動かす（動かし方は FR-RND-06 の決めたこと 1 の `--camera-motion`）。`test_pp_motion_blur_objects` は時間を固定したアニメーションのキャラクター（`test_animation_pose` と同じ形）を 1 フレーム進めて描く（描き方は決めたこと 1） |

- Volume のオーバーライドの置き場所は D-ENG-52 の (2)（RenderPipeline）、シェーダの置き場所は D-ENG-52 の (5)（`Runtime/Shaders/`）。
- 毎フレームのヒープ確保をしない（NFR-11）。パスの一時リソースは RenderGraph が持つ。

### 手順

1. URP 6.7 のドキュメントから、3 つのオーバーライドの項目、既定値、範囲の一覧を作り、出典の URL をコードのコメントに書く。3 つのオーバーライドを作り、自己登録する（Add Override のカテゴリは URP と同じ Post-processing）。
2. `DepthOfFieldMotionBlurPassSkipTests` を先に書く（下の 1）。
3. `PaniniProjection.h` と `PaniniProjectionTests` を作り、`PaniniProjectionPass` を通す（下の 2）。
4. `DepthOfFieldPasses`（Gaussian、Bokeh）を作る。
5. `MotionBlurPass` を作る（Camera Only と Camera and Objects）。
6. `PostProcessPass` のスタブを替える。前のテストシーンの候補が変わらないことを確かめる（D-TST-12 の (1)。3 つのオーバーライドは前のシーンの Profile に無い）。
7. 5 つのテストシーンを作って Git に入れ、ヘッドレス実行で候補を作る（承認待ち）。
8. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/DepthOfFieldMotionBlurPassSkipTests.cpp（FR-VOL-04 の形）
TEST_CASE("depth of field, motion blur and panini are skipped when inactive")
{
    // Depth of Field の Mode を Off、Motion Blur の Intensity を 0、Panini の Distance を 0 にした Profile で 1 フレームを組み立て、
    // 3 つのパスの名前が Render Graph の出力に無い。1 つずつ効く値にすると、そのパスだけが現れる
}

// Tests/Runtime.Tests/RenderPipeline/PaniniProjectionTests.cpp（40_検証 の画素位置の計算。記録だけ。D-PP-07）
TEST_CASE("panini projection moves known points where the CPU formula says")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    // 格子の目印（画面の中央から端までの 9 点）を描いた入力に、Distance 1、Crop to Fit 1 の Panini を掛けて読み戻し、
    // 目印の重心の位置と、PaniniProject() で求めた位置の差（画素）をログに書く。合否には使わない
    const std::vector<float> errors = MeasurePaniniMarkerErrors(gpu, {.distance = 1.0f, .crop_to_fit = 1.0f});
    for (const auto& [index, error] : std::views::enumerate(errors))
    {
        LogInfo("panini marker {}: {:.3f} px", index, error);
    }
    CHECK(gpu.GetDebugMessageCount() == 0);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で 5 つの `test_pp_<effect>` を描き（Depth of Field は Gaussian と Bokeh の両方、Motion Blur は 2 つのモード）、`--compare <候補>` と `--frames` で決まったフレームを撮って比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の暫定値の行）画素位置の計算（Panini） | `PaniniProjectionTests`: 移った先の誤差を測ってログに書く。合否には使わない（D-PP-07） | `Build/test-log.txt` の測定値 |
| （関連）パスの省略 | `DepthOfFieldMotionBlurPassSkipTests` | `Build/test-log.txt` の doctest の結果 |
| （関連）実行順 | 「Unity / URP と同じパラメータ名と実行順」（FR-PP-08）のテストで、3 つの効果の位置が URP と同じ | `Build/test-log.txt` |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: 前のシーンの Profile に 3 つのオーバーライドが無いので効かない。前のシーンが候補のまま PASS | `Build/test-results.txt` の L2 の行 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- TAA とジッタ（FR-RND-06。D-PP-01 の順、ジッタを除いた前のフレームの行列）
- アニメーション中のスキニング実行（FR-ANIM-03。前フレームの頂点）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- 3 つのオーバーライドの URP 6.7 の項目名と既定値（ドキュメントの URL と取得日をコメントに書く）。Depth of Field の Mode の enum の並びと、Off を Mode の 1 つとして持つか。
- Depth of Field と Motion Blur の段の分け方とサンプルの数を、URP のシェーダ（`GaussianDepthOfField.shader`、`BokehDepthOfField.shader`、`CameraMotionBlur.shader`）に合わせる。コードは写さず、確かめた版とファイルをコメントに書く。
- Motion Blur の Camera Only で、ジッタの分を動きに入れないこと（ジッタを除いた行列を使う。静止カメラでぼけが 0 になる）。
- Panini の Crop to Fit の式（拡大率の求め方）を URP の `PaniniProjection.shader` で確かめる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Motion Blur の画像テストの動き: TAA の再投影のテスト（FR-RND-06）と同じく、既知のオフセットでカメラを動かす。Camera and Objects は、時間を固定したアニメーションのキャラクター（`test_animation_pose` と同じ形）を 1 フレーム進めて描く。
- 40_検証 の暫定値の行「画素位置の計算」の Panini Projection の分は、既知の点の移った先を CPU の式と比べて測り、値を記録する。合否には使わない（D-PP-07）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

1. 自己解決（D-PH-31）: アニメーション中のスキニング実行（FR-ANIM-03）の決めたこと 3 と同じにする。`test_pp_motion_blur_objects` は、マニフェストの項目の `args` に `--animation-time 0.5 --frames 2 --fixed-delta 0.0166667` を書き（FR-ANIM-02 の決めたこと 3）、1 フレーム目を t = 0.5 秒の姿勢、2 フレーム目を固定の経過時間だけ進めた姿勢で描いて、2 フレーム目の出力を比べる。Camera Only の `test_pp_motion_blur` のカメラの動きは、FR-RND-06 の決めたこと 1 の `--camera-motion` で与える。理由: 07 で決めた引数の意味をそのまま使い、新しい引数を足さずに済む。
