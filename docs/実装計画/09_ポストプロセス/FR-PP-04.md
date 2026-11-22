# FR-PP-04 カラーグレーディング効果

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-02、D-PP-05、§3.1、§3.2、D-VOL-12、D-ENG-52、D-ENG-59）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Curve の保存形式）、[40_検証](../../仕様書/品質/40_検証.md) の LUT の行から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: LUT が CPU 参照実装と一致する（≤ 2/255）。

要件: Channel Mixer、Lift Gamma Gain、Shadows Midtones Highlights、Split Toning、Color Curves、Color Lookup。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ChannelMixer.h/.cpp` | `ChannelMixer` | Red / Green / Blue 出力ごとの係数 |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/LiftGammaGain.h/.cpp` | `LiftGammaGain` | Lift、Gamma、Gain |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ShadowsMidtonesHighlights.h/.cpp` | `ShadowsMidtonesHighlights` | 各色 ＋ 範囲 |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/SplitToning.h/.cpp` | `SplitToning` | Shadows、Highlights、Balance |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ColorCurves.h/.cpp` | `ColorCurves` | Master / Red / Green / Blue / Hue vs Hue / Hue vs Sat / Sat vs Sat / Lum vs Sat |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ColorLookup.h/.cpp` | `ColorLookup` | Lookup Texture（URP と同じ、横に並べた 2D のストリップ。読める大きさも URP のドキュメントに合わせる）、Contribution |
| RenderPipeline | `RenderPipeline/PostProcess/CurveTexture.h/.cpp` | `SDEngine::RenderPipeline::CurveTexture` | Color Curves のカーブを、LUT ビルダーが読める形に焼く。VolumeStack のハッシュが変わったときだけ作り直す（D-PP-02） |
| RenderPipeline | `RenderPipeline/Volume/AnimationCurve.h/.cpp` | `SDEngine::RenderPipeline::AnimationCurve::Evaluate` | Curve パラメータ（D-VOL-02）の評価。キーと前後の繰り返しは [13_Volume](../../仕様書/描画/13_Volume.md) §3.2 の形（Unity の AnimationCurve と同じ。weighted は持たない）。Volume のパラメータと同じ RenderPipeline に置く（D-ENG-52 の (2)） |
| RenderPipeline（変更） | `ColorGradingLutPass`、`UberPass` | — | 5 つの効果を LUT ビルダーに足す。Color Lookup を当てる位置は、§3.1 で確かめた URP の順序に従う |
| シェーダ | `Runtime/Shaders/PostProcess/`: `ColorGradingLut.hlsl`（変更）、`Uber.hlsl`（変更） | — | 各効果の式 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.h/.cpp`（変更） | — | CPU 参照実装に 6 つの効果を足す |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ColorGradingEffectsTests.cpp`、`AnimationCurveTests.cpp` | — | 受け入れ条件 1。カーブの評価 |

- 項目の全部、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。
- カーブを編集する画面は「Color Curves 用カーブエディタ」（FR-INS-10）で作る。この要件は、Profile のファイル（D-ENG-59 の YAML）に書いたカーブで確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. LUT が CPU 参照実装と ≤ 2/255 | `ColorGradingEffectsTests`: 効果ごとに値を変えて LUT を焼いて読み戻し、CPU 参照実装と各チャンネルを比べる。Color Lookup は §3.1 で確かめた URP の順序に従い、内部の LUT に入らないなら、Uber の出力を読み戻して CPU 参照実装と ≤ 2/255 で比べる | `Build/test-log.txt` の doctest の結果 |
| （関連）カーブの評価 | `AnimationCurveTests`: キーの上、キーの間、前後の繰り返しの値を、Unity の AnimationCurve と同じ式で求めた値と比べる | 同上 |
| （D-VOL-12）Curve のブレンド | Curve のブレンドは t > 0 で置き換える形（D-VOL-12）。URP の Color Curves のブレンドとの差を確かめて記録し、差があれば報告する | `Build/test-log.txt` の記録 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。LUT ビルダーと §3.1 の順序の確認）
- 無効な効果のパス省略（FR-VOL-04）、Volume のコア（FR-VOL-01。Curve と Texture のパラメータ型）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Color Lookup の判定: §3.1 で確かめた URP の順序に従う。内部の LUT に入らないなら、Uber の出力を読み戻して CPU 参照実装と ≤ 2/255 で比べる。
- Lookup Texture の形式は URP と同じ（横に並べた 2D のストリップ）。読める大きさも URP のドキュメントに合わせる。
