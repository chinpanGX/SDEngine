# FR-PP-05 被写界深度とモーションブラー

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01、D-PP-05、§3.2、Q-ANIM-05）、[40_検証](../../仕様書/品質/40_検証.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。

要件: Depth of Field（Gaussian / Bokeh）、Motion Blur、Panini Projection。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/DepthOfField.h/.cpp` | `DepthOfField` | Mode（Gaussian / Bokeh）、Focus Distance、Focal Length、Aperture、Blade Count ほか |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/MotionBlur.h/.cpp` | `MotionBlur` | Mode（Camera Only / Camera and Objects）、Quality、Intensity、Clamp |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/PaniniProjection.h/.cpp` | `PaniniProjection` | Distance、Crop to Fit |
| RenderPipeline | `RenderPipeline/PostProcess/DepthOfFieldPasses.h/.cpp` | `AddGaussianDepthOfFieldPasses`、`AddBokehDepthOfFieldPasses` | D-PP-01 の順で TAA / Upscale のあと |
| RenderPipeline | `RenderPipeline/PostProcess/MotionBlurPass.h/.cpp` | `AddMotionBlurPass` | Camera Only はカメラの動きから、Camera and Objects は Motion Vectors（アニメーション中は前フレームの変形後の頂点から。Q-ANIM-05）からぼかす |
| RenderPipeline | `RenderPipeline/PostProcess/PaniniProjectionPass.h/.cpp` | `AddPaniniProjectionPass` | Motion Blur のあと、Bloom の前（D-PP-01） |
| シェーダ | `Runtime/Shaders/PostProcess/`: `DepthOfFieldGaussian.hlsl`、`DepthOfFieldBokeh.hlsl`、`MotionBlur.hlsl`、`PaniniProjection.hlsl` | — | 各効果の式 |
| テストシーン | `test_pp_depth_of_field`、`test_pp_motion_blur`、`test_pp_motion_blur_objects`、`test_pp_panini_projection` | — | 受け入れ条件 1（FR-PP-01 で決めた共通のシーンの Profile を替えたもの）。Motion Blur の Camera Only は、TAA の再投影のテスト（FR-RND-06）と同じく既知のオフセットでカメラを動かす。Camera and Objects は、時間を固定したアニメーションのキャラクター（`test_animation_pose` と同じ形）を 1 フレーム進めて描く |
| Tests | `Tests/Runtime.Tests/RenderPipeline/PaniniProjectionTests.cpp` | — | Panini Projection で既知の点が移った先を、CPU の式と比べて測る（記録だけ。D-PP-07） |

- 項目の全部、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。
- 各オーバーライドの `IsActive()` を実装し、効かないときはパスを足さない（FR-VOL-04）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_pp_<effect>` を描き（Depth of Field は Gaussian と Bokeh の両方、Motion Blur は 2 つのモード）、`--compare <候補>` と `--frames` で決まったフレームを撮って比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の暫定値の行）画素位置の計算（Panini） | `PaniniProjectionTests`: 移った先の誤差を測ってログに書く。合否には使わない（D-PP-07） | `Build/test-log.txt` の測定値 |
| （関連）実行順 | 「Unity / URP と同じパラメータ名と実行順」（FR-PP-08）のテストで、3 つの効果の位置が URP と同じ | `Build/test-log.txt` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- TAA とジッタ（FR-RND-06。D-PP-01 の順と Motion Vectors）
- アニメーション中のスキニング実行（FR-ANIM-03。前フレームの頂点）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Motion Blur の画像テストの動き: TAA の再投影のテスト（FR-RND-06）と同じく、既知のオフセットでカメラを動かす。Camera and Objects は、時間を固定したアニメーションのキャラクター（`test_animation_pose` と同じ形）を 1 フレーム進めて描く。
- 40_検証 の暫定値の行「画素位置の計算」の Panini Projection の分は、既知の点の移った先を CPU の式と比べて測り、値を記録する。合否には使わない（D-PP-07）。
