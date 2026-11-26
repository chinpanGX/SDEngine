# FR-PP-07 AgX・HDR 出力

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-08、§3.2 の注記、D-RND-09、Q-RND-02）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表から作った。着手するときに詳細に書き足す。2026-11-25 に、まとまり 10 から 09 の最後（FR-GV-01 のあと）へ移した（D-PH-56。`Tonemapping`、`ColorGradingLutPass`、`FinalPass`、`Tonemapping.hlsli`、`ColorGradingLutReference` を変える要件を 1 つのブランチで続けて作るため。先に要るものは 09 までにそろう）。

### 受け入れ条件（仕様書のまま）

1. 確定: AgX は、同じ式の CPU 参照実装の値と、各チャンネルの最大誤差 ≤ 2/255。
2. HDR10（PQ）は、ST 2084 のエンコード式の CPU 実装と、読み戻した値が 10 ビット換算で ±1 コード。
3. scRGB は、Paper White を 80 nit 基準（scRGB の 1.0 = 80 nit）で換算した値と相対誤差 ≤ 1e-3。
4. スワップチェーンの色空間は、`CheckColorSpaceSupport` と `SetColorSpace1` の成功で確かめる。HDR 対応の出力が無い環境では SKIP とし、SKIP は合格に数えない（その部分は「実装済み・未検証」のまま、最後の人の確認で扱う）。
5. HDR モニタでの表示は、最後の人の確認（L3）で 1 回目視する（表示装置の出力はソフトから観測できないため。利用者は HDR 対応のモニタを持っている。2026-11-21 に確認）。

要件: AgX（公開されている AgX の式をシェーダに書く）、HDR10（PQ）/ scRGB 出力（Paper White、Min / Max Nits。§3.2 の注記）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline（変更） | `RenderPipeline/PostProcess/Overrides/Tonemapping.h/.cpp` | `Tonemapping` | AgX を実装する（FR-PP-01 の「未実装」の警告を外す）。HDR 出力時の Paper White、Min Nits、Max Nits（§3.2 の注記） |
| RenderPipeline（変更） | `RenderPipeline/PostProcess/ColorGradingLutPass.h/.cpp` | — | AgX を、公開されている式で LUT ビルダーに入れる |
| RenderPipeline（変更） | Render Pipeline Asset | — | HDR Output（Off / HDR10 / scRGB）を持つ。Game View と、エディタ無しで動かすときのウィンドウに掛け、Scene View は SDR のまま（25_Inspector の S-10 にはもう HDR Output の行がある） |
| Editor.Core（変更） | `Inspector/RenderPipeline/RenderPipelineAssetInspectorViewModel.cs`（FR-INS-09） | — | Quality の折りたたみの HDR の次に HDR Output の行（Off / HDR10 / scRGB のドロップダウン）を足す（S-10 の並び） |
| テスト（変更） | `Tests/Editor.UiTests/Inspector/RenderPipelineAssetInspectorUiTests.cs`（FR-INS-09） | — | 期待の並びに HDR Output を足し、FR-INS-09 の受け入れ条件の「HDR Output を足したもの」を照らし合わせる（決めたこと 3） |
| RenderPipeline（変更） | `RenderPipeline/PostProcess/FinalPass.h/.cpp` | — | 出力エンコード: sRGB に加え、PQ（ST 2084）と scRGB（Paper White を 80 nit 基準で換算）（D-PP-01 の Final pass の最後） |
| RenderHardwareInterface（変更） | `RenderHardwareInterface/SwapChain.h/.cpp` | `SwapChain::SetOutputColorSpace` | HDR10 と scRGB のフォーマットと色空間に切り替える。`CheckColorSpaceSupport` で確かめてから `SetColorSpace1` を呼び、結果を `Result` で返す |
| シェーダ | `Runtime/Shaders/PostProcess/`: `Tonemapping.hlsli`（変更）、`OutputEncoding.hlsli` | — | AgX の式、PQ と scRGB のエンコード |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.h/.cpp`（変更。FR-PP-01） | — | AgX の CPU 参照実装（テストの期待値）を足す。コードは写さず、式の出典（公開されている AgX の式の出典と版）をコメントに書く |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AgxTests.cpp` | — | 受け入れ条件 1（CPU 参照実装の値と、LUT を通した GPU の出力を比べる） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/HdrOutputTests.cpp` | — | 受け入れ条件 2〜4（PQ は CPU の ST 2084 の実装、scRGB は換算の式と比べる） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. AgX ≤ 2/255 | `AgxTests`: 同じ入力の並びを GPU で通して読み戻し、同じ式の CPU 参照実装の値と各チャンネルを比べる | `Build/test-log.txt` の doctest の結果 |
| 2. PQ ±1 コード | `HdrOutputTests`: Final pass の出力を読み戻し、CPU の ST 2084 の実装と 10 ビット換算で比べる | 同上 |
| 3. scRGB ≤ 1e-3 | `HdrOutputTests`: Paper White を変えた数通りで、80 nit 基準の換算値と比べる | 同上 |
| 4. 色空間の切り替え | `HdrOutputTests`: `CheckColorSpaceSupport` と `SetColorSpace1` が成功する。HDR の出力が無ければ SKIP と書き、PASS に数えない | `Build/test-results.txt` の行（PASS または SKIP と理由） |
| （FR-INS-09 から回したもの）S-10 の HDR Output の行 | `RenderPipelineAssetInspectorUiTests`（FlaUI。L2）で、HDR Output を足した S-10 の要素の並びと名前を照らし合わせる（Render Pipeline Asset の Inspector（FR-INS-09）の決めたこと 3）。画素は比べない。デスクトップが無ければ理由付きの SKIP。動作検証の `RunTests.bat` の 2 つ目の引数は `RenderPipelineAssetInspector` | `Build/test-results.txt` の UI 自動化の行 |
| 5. HDR モニタでの目視 | 最後の人の確認（[99_人の確認](../99_人の確認.md)）で、Render Pipeline Asset の HDR Output を HDR10 と scRGB にして 1 回見る | 人の確認の記録 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。LUT ビルダー、Final pass、Tonemapping の enum）
- ウィンドウ・D3D12 初期化と画面クリア（FR-RHI-01。スワップチェーン）
- Game View（FR-GV-01。ビューごとのスワップチェーン）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- HDR 出力の切り替えは、Render Pipeline Asset に HDR Output（Off / HDR10 / scRGB）を持たせ、Game View と、エディタ無しで動かすときのウィンドウに掛ける（Scene View は SDR のまま）。25_Inspector の S-10 は 2026-11-22 に書き換えてある（下の決めたこと 3）。

### 決めたこと（2026-11-23。D-PP-08）

- ACES 2.0 と OCIO は使わない。`Tools/OcioBake/`、焼いた LUT（`Runtime/Shaders/Luts/` の `.cube`）、`Tests/Data/Tonemapping/` の OCIO の出力、PyOpenColorIO と AgX の OCIO 設定は作らず、入れない。
- AgX は、公開されている AgX の式でシェーダに書く。正しさは、同じ式の CPU 参照実装の値と比べて確かめる（各チャンネルの最大誤差 ≤ 2/255）。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

3. Render Pipeline Asset の Inspector（FR-INS-09）から回された「HDR Output を足した S-10」の照らし合わせは、この要件の動作検証の表に UI 自動化の行を置いて行う。この要件で `RenderPipelineAssetInspectorViewModel` に HDR Output の行を足し、FR-INS-09 の `RenderPipelineAssetInspectorUiTests` の期待の並びに HDR Output を足す（新しいテストのファイルは作らない）。S-10 には HDR Output の行がもうある（2026-11-22 に足した）ので、作るファイルの表と決めたことの「S-10 に先に足す」は直した。理由: FR-INS-09 の決めたこと 3（足す要件で UI 自動化のテストの期待にも足す）のとおりで、テストを 1 つのまま保てる。
