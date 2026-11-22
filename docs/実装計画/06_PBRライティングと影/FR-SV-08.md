# FR-SV-08 描画モード切替とデバッグ表示

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、§4 の「一番上の行は WPF のツールバー」）、Q-DBG-04（Rendering Debugger の Material / Lighting パネルと設定を共有する）、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

モードごとの画像テスト。単純なシーンで画素値が解析的に決まる基準を足す: Albedo 表示は基底色（線形）と ±1/255、Normal 表示は既知の面の法線の符号化値と ±2/255、Wireframe は三角形の辺の上の画素が線色で、内側が背景色

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Debug/DrawMode.h` | `SDEngine::RenderPipeline::DrawMode`、`DebugViewMode` | 描画モード（Shaded / Wireframe / Shaded Wireframe）と、デバッグ表示の種類の `enum class`。Material / Lighting のデバッグ表示（FR-DBG-07）と同じ値を使う（Q-DBG-04） |
| RenderPipeline | `RenderPipeline/Debug/DebugViewSettings.h/.cpp` | `SDEngine::RenderPipeline::DebugViewSettings` | ビューごとの今のモード。Scene View と Rendering Debugger のどちらから変えても同じ値を書き換える（Q-DBG-04） |
| RenderPipeline | `RenderPipeline/Passes/DebugViewPass.h/.cpp` | `SDEngine::RenderPipeline::DebugViewPass` | GBuffer から選んだ項目（Albedo、Normal など）を出力に書く |
| RenderPipeline | `RenderPipeline/Passes/WireframePass.h/.cpp` | `SDEngine::RenderPipeline::WireframePass` | 三角形の辺を線色で描く。Shaded Wireframe では Shaded の絵の上に重ねる |
| シェーダ | `DebugView.hlsl`、`Wireframe.hlsl` | `VSMain`、`PSMain` | 上の 2 つのパスのシェーダ |
| Runtime.exe | エディタとの通信の受け口（足す） | — | 描画モードとデバッグ表示を変えるメッセージを受け、`DebugViewSettings` に入れる |
| Editor.Core | `Editor.Core/SceneView/SceneViewToolbarViewModel.cs`（足す） | `SceneViewToolbarViewModel` | ツールバーの Shaded と Debug の選択。変えたらランタイムへメッセージを送る |
| Editor | `Editor/SceneView/SceneViewToolbar.xaml`（足す） | — | Shaded と Debug のドロップダウン（WPF のツールバー。Q-VP-05） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugViewTests.cpp` | — | 単純なシーンで Albedo、Normal、Wireframe の画素値を読み戻して判定する |
| テスト | `Tests/Editor.Tests/SceneView/SceneViewToolbarViewModelTests.cs` | — | モードを変えるとメッセージが 1 件出ることを確かめる |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。
- デバッグ表示の項目の一覧は、FR-DBG-07 と同じにする（Q-DBG-04）。この要件では、受け入れ条件にある Albedo と Normal を先に作り、残りの項目は FR-DBG-07 で足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| モードごとの画像テスト | Shaded / Wireframe / Shaded Wireframe と、デバッグ表示のそれぞれを、ヘッドレス実行（FR-TST-01）で描いて候補と比べる（D-TST-04 の画像テスト行） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| Albedo 表示が基底色（線形）と ±1/255 | 既知の基底色の平面を Albedo 表示で描いて読み戻し、各チャンネルを比べる（L2） | `Build/test-results.txt` の該当行 |
| Normal 表示が法線の符号化値と ±2/255 | 法線が既知の面を Normal 表示で描いて読み戻し、符号化値と比べる（L2） | `Build/test-results.txt` の該当行 |
| Wireframe の辺が線色、内側が背景色 | 既知の三角形を Wireframe で描き、辺の上の画素と内側の画素を読み戻して判定する（L2） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、固定露出と暫定トーンマップ（FR-RND-02）
- ランタイム画像の Scene View 表示（FR-SV-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **デバッグ表示の出力が露出、トーンマップ、sRGB の変換を通るか。** 「基底色（線形）と ±1/255」は、変換を通さない値で比べる読み方になる。おすすめ: デバッグ表示は露出とトーンマップを通さず、読み戻しは sRGB に変える前の値で比べる。
2. **Normal 表示の符号化**（ワールド空間かビュー空間か、式）。おすすめ: ワールド空間の法線を n × 0.5 + 0.5 で色にする（URP の Rendering Debugger と同じ）。
3. **Wireframe の線色と背景色。** おすすめ: 線は黒、背景は Scene View のクリア色。Wireframe は PSO の塗りつぶしを線にして描く。
