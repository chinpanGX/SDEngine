# FR-RND-08 アップスケーラの選択

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-RND-08、Q-RND-03、D-RND-01（パス 14）、D-GI-11、D-ENG-52、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-10、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.5、§3.7、[libraries](../../rules/libraries.md)、規約から作った。

### 受け入れ条件（仕様書のまま）

確定: 画像テスト。優先順位リストの選択は、環境ごとの選択結果の表の CPU テストで判定する。FSR / DLSS / XeSS は、使える環境（SDK を入手でき、ライセンス上同梱でき、GPU が対応する）でだけ判定し、使えなければ SKIP とする。SKIP は合格に数えない（その方式は「実装済み・未検証」）。ライセンスを確かめた結果は、最後の人の確認で報告する（Q-RND-03）。画質と性能は、暫定値（案）「内部解像度 720p から 1080p へのアップスケール画像と、ネイティブ 1080p の画像の FLIP の平均 ≤ 0.1。アップスケールの GPU 時間がネイティブ 1080p の 70% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Upscale/IUpscaler.h` | `SDEngine::RenderPipeline::IUpscaler` | アップスケーラの共通の口。内部解像度、ジッタ、色、深度、モーションベクトルを受けて、出力解像度の色を返す。使える環境かを返す |
| RenderPipeline | `RenderPipeline/Upscale/TaauUpscaler.h/.cpp` | `SDEngine::RenderPipeline::TaauUpscaler` | 自前の TAAU。「TAA とジッタ」（FR-RND-06）の TAA を、出力解像度で履歴を持つ形に広げる（パス 14）。SDK の調査を待たずに先に作る |
| RenderPipeline | `RenderPipeline/Upscale/FsrUpscaler.h/.cpp`、`DlssUpscaler.h/.cpp`、`XessUpscaler.h/.cpp` | `FsrUpscaler`、`DlssUpscaler`、`XessUpscaler` | 各 SDK のラッパ。ライセンスを調べて同梱できると分かったものだけ作る（決めたことの 1） |
| RenderPipeline | `RenderPipeline/Upscale/UpscalerSelector.h/.cpp` | `SDEngine::RenderPipeline::SelectUpscaler()` | 優先順位リストと環境（SDK の有無、GPU の対応）から、使う方式を決める。環境を引数で与えられる形にして、CPU テストで表と比べる |
| RenderPipeline | Render Pipeline Asset（変える） | Upscaler Priority、Render Scale | Upscaler Priority の欄を足す（S-10。D-RND-08）。Render Scale から内部解像度を決める |
| Core | `Core/ImageCompare.h/.cpp`（FR-TST-01 で作ったもの。変える） | FLIP の計算 | NVIDIA FLIP を画像比較の CLI（`Runtime.exe --compare`）に入れ、FLIP の平均を結果に書く（D-GI-11。決めたことの 2）。足すときは [libraries](../../rules/libraries.md) の手順に従う |
| シェーダ | `Runtime/Shaders/Upscale/Taau.hlsl` | `CSMain` | TAAU のコンピュート（置き場所は D-ENG-52） |
| Editor | Render Pipeline Asset の Inspector（FR-INS-09。変える） | — | Upscaler Priority の欄（並びの編集） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/UpscalerSelectorTests.cpp` | — | 環境ごとの選択結果の表の CPU テスト |
| テスト | `Tests/Runtime.Tests/Core/ImageCompareTests.cpp`（足す） | — | FLIP の計算が、FLIP の参照実装の値と一致する |
| テスト | `RunTests.bat` の L2 の行 | — | 方式ごとの画像テスト（方式ごとに別の候補。決めたことの 3）、FLIP の平均と GPU 時間の記録。使えない方式は理由付きの SKIP |

- 外部の SDK と FLIP を足すときは [libraries](../../rules/libraries.md) の手順に従う。
- ヘッドレスで方式を選ぶ起動の引数は D-EDT-16 の一覧に無いので、[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の行に足してから使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 優先順位リストの選択 | `UpscalerSelectorTests`: 環境（SDK と GPU の組み合わせ）ごとに、選ばれる方式が表と一致する | doctest の結果（`Build/test-log.txt`） |
| 画像テスト | 方式ごとにヘッドレスで描き、その方式の候補と比べる（≤ 1/255、≤ 8/255）。FSR / DLSS / XeSS は使える環境だけ。使えなければ SKIP | `Build/test-results.txt` の行（PASS / FAIL / SKIP） |
| FLIP の平均 ≤ 0.1（暫定） | 720p から 1080p へのアップスケール画像と、ネイティブ 1080p の画像の FLIP の平均を、`Runtime.exe --compare` で方式ごとに求めて記録する | 記録した値 |
| GPU 時間 ≤ ネイティブの 70%（暫定） | [40_検証](../../仕様書/品質/40_検証.md) §3.5 の測り方で、方式ごとに記録する。基準機でないときは SKIP | 記録した値 |
| ライセンスの確認（Q-RND-03） | 各 SDK のライセンスを調べた結果を、着手時に利用者に報告し、最後の人の確認でも報告する | 報告の文 |

### 先に要るもの

- TAA とジッタ（FR-RND-06）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、ACES 2.0・AgX・HDR 出力（FR-PP-07。出力段と合わせて動く。12_描画 §5）
- Render Pipeline Asset の Inspector（FR-INS-09）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. FSR / DLSS / XeSS は、着手時に 3 つのライセンスを調べて利用者に報告し、同梱できると分かったものだけ [libraries](../../rules/libraries.md) の手順で足す。調べ終わるまでは、自前の TAAU と選択の仕組みを先に作る。
2. FLIP は、この要件を作るときに画像比較の CLI に入れる（D-GI-11 と同じ）。足すときは [libraries](../../rules/libraries.md) の手順に従う。
3. 方式ごとの画像テストは、方式ごとに別の候補を保存し、SDK の版を `Tests/Images/manifest.json` に記録する。
