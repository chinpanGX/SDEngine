# FR-DBG-09 トゥーン用デバッグパネル

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」の表）、D-DBG-02（パネルを C++ から登録する）、D-DBG-03（元のデータを出す機能のあとに作る）、D-TOON-08、§3.5（登録内容の渡し方）、D-ENG-52（シェーダの置き場所）から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

表示ごとの画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Toon/ToonDebugPanel.cpp` | `SDEngine::RenderPipeline::ToonDebugPanel` | Toon パネルを自己登録する（FR-DBG-01 の仕組み。既存ファイルを変えない） |
| RenderPipeline | `RenderPipeline/Toon/ToonDebugView.h` | `SDEngine::RenderPipeline::ToonDebugViewMode` | トゥーンの表示の種類の `enum class`: Off と、Shading（Lit と Shade の混ぜ具合。Shading Shift / Shading Toony を掛けたあとの係数）、Shadow（影の受け）、GI Equalization（環境光）、Rim（MatCap と Parametric Rim）、Emission、Outline Only の 6 つ。名前は `VRMC_materials_mtoon` 1.0 の式の項にそろえる |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.cpp`、`ToonOutlinePass.cpp`（足す） | — | 選んだ表示の種類をシェーダに渡す。Outline Only では、トゥーンの本体を描かない |
| シェーダ | `Runtime/Shaders/MToon.hlsl`（足す） | — | 表示の種類ごとに、共通ヘッダ（`MToonShading.h`。FR-TOON-02）の途中の値を出す |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ToonDebugPanelTests.cpp` | — | パネルが自己登録の一覧に現れ、ウィジェットの変更が表示の種類に届くことを確かめる |

- WPF の画面は、登録内容から自動で組み立てる（D-DBG-02）ので、Editor の画面のファイルは足さない。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 表示ごとの画像テスト | Off 以外の 6 つの表示の種類ごとに、ヘッドレス実行（FR-TST-01）で `test_toon` を描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）登録とウィジェット | `ToonDebugPanelTests.cpp`（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- MToon のシェーディング（FR-TOON-02）、トゥーンのアウトライン（FR-TOON-04）（§4 の表）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 表示の種類は、Off のほかに、Lit と Shade の混ぜ具合（Shading Shift / Shading Toony を掛けたあとの係数）、影の受け、GI Equalization の環境光、Rim（MatCap と Parametric Rim）、Emission、アウトラインだけ、の 6 つにし、MToon の式の項の名前（`VRMC_materials_mtoon` 1.0）にそろえる。
