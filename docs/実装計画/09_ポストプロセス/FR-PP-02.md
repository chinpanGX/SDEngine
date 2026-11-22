# FR-PP-02 Bloom・レンズ系の効果

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01、D-PP-05、§3.2）、[40_検証](../../仕様書/品質/40_検証.md)、[41_非機能](../../仕様書/品質/41_非機能.md)（NFR-08）から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: 効果ごとの画像テスト。

要件: Bloom、Vignette、Chromatic Aberration、Lens Distortion、Film Grain。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Bloom.h/.cpp` | `Bloom` | Threshold、Intensity、Scatter、Tint、Clamp、High Quality Filtering、Dirt Texture / Intensity |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Vignette.h/.cpp` | `Vignette` | Color、Center（`Vector2`。D-VOL-12）、Intensity、Smoothness、Rounded |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ChromaticAberration.h/.cpp` | `ChromaticAberration` | Intensity |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/LensDistortion.h/.cpp` | `LensDistortion` | Intensity、X / Y Multiplier、Center、Scale |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/FilmGrain.h/.cpp` | `FilmGrain` | Type（種類の名前は URP と同じ）、Intensity、Response |
| Tools | `Tools/` の下のノイズテクスチャを作るスクリプト | — | Film Grain の Type ごとのノイズテクスチャを作る。Unity の資材は使わない（NFR-08）。作ったテクスチャは同梱する |
| RenderPipeline | `RenderPipeline/PostProcess/BloomPass.h/.cpp` | `AddBloomPasses` | Bloom のしきい値と、縮小・拡大の段（D-PP-01 の順で Uber の前） |
| RenderPipeline（変更） | `UberPass`、`FinalPass` | — | Uber: Lens Distortion → Chromatic Aberration → Bloom 合成（+Dirt）→ Vignette のスタブを実装に替える。Final: Film Grain のスタブを実装に替える（D-PP-01） |
| シェーダ | `Runtime/Shaders/PostProcess/`: `Bloom.hlsl`、`Uber.hlsl`（変更）、`Final.hlsl`（変更） | — | 各効果の式 |
| テストシーン | `test_pp_bloom`、`test_pp_vignette`、`test_pp_chromatic_aberration`、`test_pp_lens_distortion`、`test_pp_film_grain` | — | 受け入れ条件 1（FR-PP-01 で決めた共通のシーンの Profile を替えたもの） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/LensDistortionTests.cpp` | — | Lens Distortion で既知の点が移った先を、CPU の式と比べて測る（記録だけ。D-PP-07） |

- 項目の全部、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。
- 各オーバーライドの `IsActive()` を実装し、効果が 0 のときはパスを足さない（FR-VOL-04）。効果ごとにそのテストを足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 効果ごとの画像テスト | ヘッドレス実行（FR-TST-01）で 5 つの `test_pp_<effect>` を描き、画像比較の CLI で候補と比べる。Film Grain のずらしは、フレーム番号から決まる値にして、同じフレーム数なら同じ画像になるようにする（D-TST-04 は決定的なパスが前提） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の暫定値の行）画素位置の計算（Lens Distortion） | `LensDistortionTests`: 移った先の誤差を測ってログに書く。合否には使わない（D-PP-07） | `Build/test-log.txt` の測定値 |
| （関連）パスの省略 | 効果を 0 にした Profile で、その効果のパスが Render Graph の出力に無い（FR-VOL-04 のテストの形） | `Build/test-log.txt` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Film Grain のノイズテクスチャは、作るスクリプトを `Tools/` に置き、作ったテクスチャを同梱する（Unity の資材は使わない。NFR-08）。種類の名前は URP と同じにする。
- 40_検証 の暫定値の行「画素位置の計算」の Lens Distortion の分は、既知の点の移った先を CPU の式と比べて測り、値を記録する。合否には使わない（D-PP-07）。
