# FR-PP-07 ACES 2.0・AgX・HDR 出力

| 項目 | 内容 |
|---|---|
| まとまり | [10 TAAと画面空間エフェクト](../10_TAAと画面空間エフェクト.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-03、§3.2 の注記、D-RND-09、D-ENG-07、D-ENG-52、Q-RND-02）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表、[libraries](../../rules/libraries.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 確定: ACES 2.0 が OCIO の出力と一致する（最大誤差 ≤ 2/255）。
2. AgX は、公開されている OCIO の AgX 設定の出力と、各チャンネルの最大誤差 ≤ 2/255（ACES 2.0 と同じ）。OCIO の設定が入手できなければ、公開された AgX の式の CPU 参照実装と比べ、どちらを使ったかを記録する。
3. HDR10（PQ）は、ST 2084 のエンコード式の CPU 実装と、読み戻した値が 10 ビット換算で ±1 コード。
4. scRGB は、Paper White を 80 nit 基準（scRGB の 1.0 = 80 nit）で換算した値と相対誤差 ≤ 1e-3。
5. スワップチェーンの色空間は、`CheckColorSpaceSupport` と `SetColorSpace1` の成功で確かめる。HDR 対応の出力が無い環境では SKIP とし、SKIP は合格に数えない（その部分は「実装済み・未検証」のまま、最後の人の確認で扱う）。
6. HDR モニタでの表示は、最後の人の確認（L3）で 1 回目視する（表示装置の出力はソフトから観測できないため。利用者は HDR 対応のモニタを持っている。2026-11-21 に確認）。

要件: ACES 2.0（OCIO でベイクした LUT）、AgX、HDR10（PQ）/ scRGB 出力（Paper White、Min / Max Nits。§3.2 の注記）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Tools | `Tools/OcioBake/`（Python。D-ENG-52） | — | PyOpenColorIO で OCIO をツールとしてだけ使い（D-ENG-07）、ACES 2.0 の LUT（SDR は sRGB 出力、HDR は Max Nits 1000 nit の Rec.2100 PQ 出力）と、テストの比較に使う OCIO の出力（ACES 2.0、AgX）を焼く。エンジンには組み込まない。焼いた結果は Git に入れ、テストの実行に OCIO を要らないようにする |
| エンジンが読むデータ | `Runtime/Shaders/Luts/`（`.cube`） | — | 焼いた ACES 2.0 の LUT。シェーダと同じ考えで置き、ビルドでシェーダと一緒に `Build/bin/<構成>/Shaders/Luts/` にコピーする（D-ENG-52 の (5)） |
| RenderPipeline（変更） | `RenderPipeline/PostProcess/Overrides/Tonemapping.h/.cpp` | `Tonemapping` | ACES 2.0 と AgX を実装する（FR-PP-01 の「未実装」の警告を外す）。HDR 出力時の Paper White、Min Nits、Max Nits（§3.2 の注記） |
| RenderPipeline（変更） | `RenderPipeline/PostProcess/ColorGradingLutPass.h/.cpp` | — | ACES 2.0 は焼いた LUT を引き、AgX は Troy Sobotka が公開している AgX の OCIO 設定から焼いた LUT（入手できなければ式）で LUT ビルダーに入れる |
| RenderPipeline（変更） | Render Pipeline Asset | — | HDR Output（Off / HDR10 / scRGB）を持つ。Game View と、エディタ無しで動かすときのウィンドウに掛け、Scene View は SDR のまま（25_Inspector の S-10 に先に足す） |
| RenderPipeline（変更） | `RenderPipeline/PostProcess/FinalPass.h/.cpp` | — | 出力エンコード: sRGB に加え、PQ（ST 2084）と scRGB（Paper White を 80 nit 基準で換算）（D-PP-01 の Final pass の最後） |
| RenderHardwareInterface（変更） | `RenderHardwareInterface/SwapChain.h/.cpp` | `SwapChain::SetOutputColorSpace` | HDR10 と scRGB のフォーマットと色空間に切り替える。`CheckColorSpaceSupport` で確かめてから `SetColorSpace1` を呼び、結果を `Result` で返す |
| シェーダ | `Runtime/Shaders/PostProcess/`: `Tonemapping.hlsli`（変更）、`OutputEncoding.hlsli` | — | AgX の式、PQ と scRGB のエンコード |
| Tests | `Tests/Runtime.Tests/RenderPipeline/Aces2AgxTests.cpp` | — | 受け入れ条件 1、2（焼いた OCIO の出力と、LUT を通した GPU の出力を比べる） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/HdrOutputTests.cpp` | — | 受け入れ条件 3〜5（PQ は CPU の ST 2084 の実装、scRGB は換算の式と比べる） |
| テストのデータ | `Tests/Data/Tonemapping/`（OCIO の出力。D-TST-09） | — | `Tools/OcioBake/` で焼いた比較用の値。焼いたときの OCIO の版、設定、AgX の設定の入手先と版を一緒に残す |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ACES 2.0 ≤ 2/255 | `Aces2AgxTests`: 同じ入力の並びを GPU で通して読み戻し、OCIO の出力と各チャンネルを比べる | `Build/test-log.txt` の doctest の結果 |
| 2. AgX ≤ 2/255 | 同上。OCIO の設定と式のどちらを使ったかと、設定の入手先と版をログに書く | 同上 |
| 3. PQ ±1 コード | `HdrOutputTests`: Final pass の出力を読み戻し、CPU の ST 2084 の実装と 10 ビット換算で比べる | 同上 |
| 4. scRGB ≤ 1e-3 | `HdrOutputTests`: Paper White を変えた数通りで、80 nit 基準の換算値と比べる | 同上 |
| 5. 色空間の切り替え | `HdrOutputTests`: `CheckColorSpaceSupport` と `SetColorSpace1` が成功する。HDR の出力が無ければ SKIP と書き、PASS に数えない | `Build/test-results.txt` の行（PASS または SKIP と理由） |
| 6. HDR モニタでの目視 | 最後の人の確認（[99_人の確認](../99_人の確認.md)）で、Render Pipeline Asset の HDR Output を HDR10 と scRGB にして 1 回見る | 人の確認の記録 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。LUT ビルダー、Final pass、Tonemapping の enum）
- ウィンドウ・D3D12 初期化と画面クリア（FR-RHI-01。スワップチェーン）
- Game View（FR-GV-01。ビューごとのスワップチェーン）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- OCIO は `Tools/OcioBake/` の Python のスクリプトから PyOpenColorIO で使い、LUT と比較用の値を焼く。焼いた結果は Git に入れ、テストはそれを読む（D-ENG-52）。入手元、版、ライセンスは [libraries](../../rules/libraries.md) の手順で一覧に足す。
- ACES 2.0 の出力: SDR は sRGB 出力の LUT を 1 つ焼いて受け入れ条件 1 の比較に使う。HDR は Max Nits の代表値（1000 nit）の Rec.2100 PQ 出力を焼く。
- AgX は Troy Sobotka が公開している AgX の OCIO 設定を使い、入手先と版を記録する。入手できなければ受け入れ条件 2 のとおり式の参照実装に替える。
- 焼いた LUT は、エンジンが起動時に読むデータとしてシェーダと同じ考えで `Runtime/Shaders/Luts/` に置き、ビルドで `Build/bin/<構成>/Shaders/Luts/` にコピーする。形式は OCIO が書ける `.cube`。
- HDR 出力の切り替えは、Render Pipeline Asset に HDR Output（Off / HDR10 / scRGB）を持たせ、Game View と、エディタ無しで動かすときのウィンドウに掛ける（Scene View は SDR のまま）。25_Inspector の S-10 を先に書き換える（仕様書の変更）。
- HDR で Max Nits が 1000 nit 以外のときの ACES 2.0 は、1000 nit の LUT だけを焼いて進め、ほかの値のときの出力の違いを記録し、最後の人の確認（[99](../99_人の確認.md)）で決める（D-PH-23。2026-11-22、利用者の決定）。
