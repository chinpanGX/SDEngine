# FR-DBG-07 Material / Lighting のデバッグ表示

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §2、§4 の「パネルと、先に要る機能」の表）、Q-DBG-04（Scene View の Debug と設定を共有する）、D-DBG-02（パネルを C++ から登録する）、§3.5（登録内容の渡し方）、D-ENG-52（シェーダの置き場所）から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

表示ごとの画像テスト（D-TST-04 の画像テスト行）。Scene View の Debug の設定と共有する（Q-DBG-04）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/MaterialDebugPanel.cpp` | `SDEngine::RenderPipeline::MaterialDebugPanel` | Material パネル（Albedo / Normal / Smoothness / Metallic / Ambient Occlusion）を自己登録する（FR-DBG-01 の仕組み。既存ファイルを変えない） |
| RenderPipeline | `RenderPipeline/Debug/LightingDebugPanel.cpp` | `SDEngine::RenderPipeline::LightingDebugPanel` | Lighting パネル（ライティングのみ、CSM の分割）を自己登録する。クラスタのライトの上限を超えて捨てた数（FR-RND-03）を、読み取り専用の値として出す（表示の項目とは別） |
| RenderPipeline | `RenderPipeline/Debug/DrawMode.h`（足す） | `SDEngine::RenderPipeline::DebugViewMode` | 描画モード切替とデバッグ表示（FR-SV-08）で作った値に、残りの項目を足す。名前は URP の Rendering Debugger にそろえる |
| RenderPipeline | `RenderPipeline/Passes/DebugViewPass.cpp`（足す） | — | Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割の色分けを出す |
| シェーダ | `Runtime/Shaders/DebugView.hlsl`（足す） | — | 上の項目の出力。「ライティングのみ」は Albedo を白にして、拡散と鏡面の直接光と環境光を足したもの。Ambient Occlusion は GBuffer1 の A（マテリアルの Occlusion） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugViewSettingsTests.cpp` | — | パネルのウィジェットの変更と Scene View からの変更が、同じ `DebugViewSettings` を書き換えることを確かめる（Q-DBG-04） |

- 表示の項目は、仕様書に書かれた 7 つ（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割）だけにする。
- Ambient Occlusion は、GTAO と SSR（FR-RND-07）ができたら、GTAO と掛け合わせた値に変える。
- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- WPF の画面は、登録内容から自動で組み立てる（D-DBG-02）ので、Editor の画面のファイルは足さない。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 表示ごとの画像テスト | 7 つの表示の項目ごとに、ヘッドレス実行（FR-TST-01）で同じシーンを描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。CSM の分割は `test_shadows` で描く | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| Scene View の Debug の設定と共有する | C++ のテストで、パネルのウィジェットを変えると Scene View の値が変わり、その逆も同じになることを確かめる（L1）。プロセスをまたぐ形は、統合テストでメッセージの往復を確かめる（L2） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03）、影（CSM・シャドウアトラス）（FR-RND-04）（§4 の表）
- 描画モード切替とデバッグ表示（FR-SV-08）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 表示の項目は、仕様書に書かれた 7 つ（Albedo、Normal、Smoothness、Metallic、Ambient Occlusion、ライティングのみ、CSM の分割）だけにし、名前は URP の Rendering Debugger にそろえる。
2. 「ライティングのみ」は、Albedo を白にして、拡散と鏡面の直接光と環境光を足したもの（URP の Lighting Debug Mode と同じ考え方）。
3. Ambient Occlusion は GBuffer1 の A（Occlusion）を出し、GTAO（FR-RND-07）ができたら掛け合わせた値に変える。
