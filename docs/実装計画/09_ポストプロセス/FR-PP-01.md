# FR-PP-01 PP パイプラインの骨格と基本トーンマップ

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01〜03、D-PP-06、§3.2）、D-ENG-52、D-TST-09、D-ENG-59、D-ENG-61、D-ENG-62、D-TST-12、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Default Profile の中身）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: GPU で焼いた LUT が CPU 参照実装と一致する（≤ 2/255）。
2. 画像テスト。

要件: PP パイプラインの骨格（PostProcessPass、Uber / Final、効果ごとのスタブ）、LUT ビルダー（D-PP-02）、Tonemapping（全モードの enum を持ち、Neutral / ACES / PBR Neutral を実装）、Color Adjustments、White Balance、ディザ。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/PostProcessPass.h/.cpp` | `SDEngine::RenderPipeline::PostProcessPass` | パス 15（Post Process）。D-PP-01 の順に効果のパスを RenderGraph に足す。まだ作っていない効果はスタブ。`IsActive()` が false の効果は足さない（FR-VOL-04） |
| RenderPipeline | `RenderPipeline/PostProcess/ColorGradingLutPass.h/.cpp` | `AddColorGradingLutPass` | LUT ビルダー: White Balance から Tonemapping までを LogC 空間の 32³ の 3D LUT にコンピュートで焼く。VolumeStack のハッシュが変わったフレームだけ作り直す（D-PP-02） |
| RenderPipeline | `RenderPipeline/PostProcess/UberPass.h/.cpp` | `AddUberPass` | Lens Distortion 〜 Vignette（スタブ）と、Color Grading LUT の適用（トーンマップ込み） |
| RenderPipeline | `RenderPipeline/PostProcess/FinalPass.h/.cpp` | `AddFinalPass` | Film Grain（スタブ）、ディザ、出力エンコード（sRGB。PQ / scRGB は FR-PP-07） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Tonemapping.h/.cpp` | `Tonemapping`、`TonemappingMode` | Mode の enum は D-PP-03 の 6 つ（ファイルには整数で書く。D-ENG-61 (1)。値は D-PP-03 の並びで宣言の順に 0 から振って明示し、振り直さない: None 0、Neutral 1、ACES 2、ACES 2.0 3、AgX 4、PBR Neutral 5。D-ENG-62 (1)。[13_Volume](../../仕様書/描画/13_Volume.md) の例）。Neutral / ACES / PBR Neutral を実装する。ACES 2.0 と AgX は FR-PP-07 まで None と同じに扱い、Console に「未実装」の警告を 1 回出す。PBR Neutral は「固定露出と暫定トーンマップ」（FR-RND-02）の暫定トーンマップを LUT に移す |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ColorAdjustments.h/.cpp` | `ColorAdjustments` | Post Exposure、Contrast、Color Filter、Hue Shift、Saturation |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/WhiteBalance.h/.cpp` | `WhiteBalance` | Temperature、Tint |
| RenderPipeline（変更） | Default Profile | — | Exposure と Tonemapping（PBR Neutral）だけを入れる（[13_Volume](../../仕様書/描画/13_Volume.md) §3.2）。Exposure の本体は FR-PP-03 |
| シェーダ | `Runtime/Shaders/PostProcess/`: `ColorGradingLut.hlsl`、`Uber.hlsl`、`Final.hlsl`、`Tonemapping.hlsli`、`ColorSpace.hlsli` | — | LUT ビルダー、Uber、Final、トーンマップの式、LogC と色空間の変換 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.h/.cpp` | `BuildColorGradingLutReference` | LUT ビルダーの CPU 参照実装（テストの期待値）。Neutral と ACES は URP のシェーダの式に合わせる。コードは写さず、式の出典（URP のファイルと版、ACES の元の公開実装）をコメントに書く |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutTests.cpp` | — | 受け入れ条件 1 |
| テストシーン | `Tests/Scenes/test_pp_tonemapping.scene`、`test_pp_color_adjustments.scene`、`test_pp_white_balance.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 2（D-TST-05 の `test_pp_<effect>`）。全効果で共通の小さなシーン（色の帯と明るさの段階が並ぶ面、球、床、Directional Light、固定露出）を 1 つ作り、効果ごとに Global Volume の Profile だけを替える。FR-PP-02〜07 も同じものを使う |

- 着手の最初に、LUT の中の効果の順序を URP の LUT ビルダー（`LutBuilderHdr`）のソースで確かめ、順序と出典（ファイルと版）を [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §3.1 に書き足す（仕様書の指示）。
- パラメータの全項目、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。
- Volume の置き場所は D-ENG-52 の (2)、シェーダの置き場所は D-ENG-52 の (5)（`Runtime/Shaders/`）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. LUT が CPU 参照実装と ≤ 2/255 | `ColorGradingLutTests`: Tonemapping の 3 モード、Color Adjustments と White Balance の値を変えた組み合わせで 32³ の LUT を焼いて読み戻し、各チャンネルを比べる | `Build/test-log.txt` の doctest の結果 |
| 2. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_pp_<effect>` を描き、画像比較の CLI で候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （関連）未実装のモード | ACES 2.0 と AgX を選んだとき、None と同じ出力になり、警告が 1 回だけ出る（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）PBR Neutral | 「固定露出と暫定トーンマップ」（FR-RND-02）の公式サンプル実装との一致（≤ 2/255）が、LUT に移したあとも通る | `Build/test-results.txt` |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (2)（切れない）: 暫定トーンマップ（FR-RND-02）を LUT に移し、Final のディザと出力エンコードを足すので、06〜08 のテストシーンの候補で差が出たものは、未承認（`approved: false`）のものに限って作り直してよい。作り直したら、変更履歴（40_検証 §3.9）に要件 ID、シーン名、理由を書く。承認済みの golden は書き換えない | 変更履歴の行、`Tests/Images/manifest.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- 無効な効果のパス省略（FR-VOL-04）、Volume のコア（FR-VOL-01）
- 固定露出と暫定トーンマップ（FR-RND-02）、Deferred 描画の骨格（FR-RND-01）
- Render Graph のパス登録（FR-RG-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `test_pp_<effect>` は、全効果で共通の小さなシーン（色の帯と明るさの段階が並ぶ面、球、床、Directional Light、固定露出）を 1 つ作り、効果ごとに Global Volume の Profile だけを替える。FR-PP-02〜07 も同じものを使う。細かい中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。
- ACES 2.0 と AgX は、FR-PP-07 までは None と同じに扱い、Console に「未実装」の警告を 1 回出す。
- Neutral と ACES の CPU 参照実装は URP のシェーダの式に合わせる。コードは写さず、式の出典（URP のファイルと版、ACES の元の公開実装）を参照実装のコメントに書く。
