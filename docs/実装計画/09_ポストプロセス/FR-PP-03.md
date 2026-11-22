# FR-PP-03 Exposure（自動・物理カメラ）

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-01、D-PP-04、§3.2）、[02_規約](../../仕様書/基盤/02_規約.md)（D-CNV-04）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、D-ENG-59 から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ヒストグラムの度数が CPU の値と完全一致する。
2. 露出を +1 EV 変えたとき、ライティングの出力が 2 倍になる（相対誤差 ≤ 1e-3。プリエクスポージャ）。
3. 「明るいシーンと暗いシーンで、読み戻した EV が期待値に収束する」は、暫定値（案）「輝度が一様なシーンで、60 フレーム後の EV が、CPU でヒストグラムから求めた期待値と ±0.1 EV 以内（Adaptation Speed は既定値）」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。
4. 自動露出が昼と夜の明るさの差に追従する（FR-TOD-05）も、同じ値を使う。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/Exposure.h/.cpp` | `Exposure`、`ExposureMode` | 拡張のオーバーライド（D-PP-04。Add Override のカテゴリは Exposure。D-VOL-10）。Mode（Fixed / Automatic Histogram / Physical Camera）、Fixed EV100、Compensation、Limit Min / Max、Adaptation Speed、Histogram Percentages（§3.2 の名前）。ほかの項目と既定値は HDRP の Exposure のドキュメントに合わせ、出典の URL を付ける |
| RenderPipeline | `RenderPipeline/PostProcess/ExposurePasses.h/.cpp` | `AddExposureHistogramPass`、`AddExposureAdaptPass` | D-PP-01 の先頭の「Exposure（自動露出の計測）」。Scene Color の輝度のヒストグラム（HDRP と同じ 128 ビン。EV の範囲は HDRP の既定）を作り、Histogram Percentages の範囲から EV を求め、Adaptation Speed で近づける |
| RenderPipeline | `RenderPipeline/PostProcess/ExposureState.h/.cpp` | `SDEngine::RenderPipeline::ExposureState` | 今の露出を持つ GPU のバッファ。テストと Rendering Debugger（FR-DBG-10）が読み戻す |
| RenderPipeline（変更） | Deferred Lighting、Toon Forward、Sky、透明、発光 | — | プリエクスポージャ: ライティングの出力に、前のフレームで求めた露出を掛ける（HDRP と同じ。D-PP-04、D-CNV-04）。Physical Camera は「固定露出と暫定トーンマップ」（FR-RND-02）の物理カメラの値を使う |
| シェーダ | `Runtime/Shaders/`: `PostProcess/ExposureHistogram.hlsl`、`PostProcess/ExposureAdapt.hlsl`、`Common/Exposure.hlsli` | — | ヒストグラム、EV の計算、プリエクスポージャの係数 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ExposureTests.cpp` | — | 受け入れ条件 1〜3 |
| テストシーン | `Tests/Scenes/test_pp_exposure.scene`（D-TST-09、D-ENG-59） | — | 輝度が一様なシーン（受け入れ条件 3） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ヒストグラムの度数が完全一致 | `ExposureTests`: 決まった入力で GPU のヒストグラムを読み戻し、同じ入力から CPU で数えた度数と比べる | `Build/test-log.txt` の doctest の結果 |
| 2. +1 EV で 2 倍（≤ 1e-3） | `ExposureTests`: 露出だけを +1 EV 変えて 2 回描き、露出が落ち着いてから Scene Color（ライティングの出力）を読み戻して比べる（前のフレームの露出を使うため） | 同上 |
| 3. 60 フレーム後の EV ±0.1（暫定） | `ExposureTests`（doctest の GPU のテスト。D-TST-11）で `test_pp_exposure` を 60 フレーム描き、読み戻した EV と、CPU でヒストグラムから求めた期待値を比べ、値を記録する | `Build/test-log.txt` の測定値。[実装で確定すること](../../仕様書/実装で確定すること.md) への記録 |
| 4. 昼夜の追従も同じ値を使う | 3 の値（60 フレーム、±0.1 EV）を `Tests/tolerances.json` の 1 つの項目に置き、`ExposureTests` がその項目を読むことを、この要件の番で確かめる。すぐ後ろの「昼夜の明るさへの自動露出の追従」（FR-TOD-05）のテストも同じ項目を読む。追従そのものの判定は FR-TOD-05 の受け入れ条件（D-PH-14） | `Build/test-log.txt`、`Tests/tolerances.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- 固定露出と暫定トーンマップ（FR-RND-02）、Deferred 描画の骨格（FR-RND-01）、MToon のシェーディング（FR-TOON-02）、大気散乱の空と環境光（FR-RND-05）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- Exposure の項目は §3.2 の主なパラメータの名前を使い、ほかの項目と既定値は HDRP の Exposure のドキュメントに合わせ、出典の URL を付ける。
- ヒストグラムは HDRP と同じ 128 ビン。EV の範囲は HDRP の既定に合わせる。
- プリエクスポージャには、前のフレームで求めた露出を使う（HDRP と同じ）。受け入れ条件 2 は、露出が落ち着いてから測る。
