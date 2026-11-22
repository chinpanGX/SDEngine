# FR-INS-09 Render Pipeline Asset の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、§4 の S-10 とその注）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Default Profile の置き場所と中身）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注（Toon: Receive SSAO / SSR）、D-RG-05、D-ENG-52（Render Pipeline Asset は `Assets/Settings/`）、D-ENG-59、D-ENG-60（Render Pipeline Asset のファイルと読み込みの向き）、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

UI 自動化（FlaUI）: S-10 の要素が、この仕様書の S-10 の図（02 の S-10 に、Default Volume Profile と Toon: Receive SSAO / SSR を足したもの）の並びと名前で存在する（画素は判定しない）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/RenderPipelineAsset.h/.cpp` | `SDEngine::RenderPipeline::RenderPipelineAsset` | Asset が返す CPU のデータ（`RenderPipelineAssetDesc`）を受け取り（D-ENG-60）、S-10 の全項目（Rendering、Quality、Shadows、Post-processing、Default Volume Profile、Toon: Receive SSAO / SSR、Renderer Features の一覧）をランタイムで持つ。動きにつなぐのは Shadows（影（FR-RND-04）の `ShadowSettings` に渡す）と Default Volume Profile（Volume のコア（FR-VOL-01）が引く）だけ。Rendering Path の選択肢は Deferred だけ。Toon の 2 つの bool は既定 false |
| Asset | `Asset/RenderPipelineAssetLoader.h/.cpp` | `SDEngine::Asset::LoadRenderPipelineAsset()`、`RenderPipelineAssetDesc` | `Assets/Settings/` に 1 つだけ置いた Render Pipeline Asset のファイル（`.renderpipeline`。主のオブジェクトは `--- !u!114 &11400000` で、最上位の鍵は `MonoBehaviour:`、型名を `m_TypeName` に持ち、項目は S-10 の並び。値は bool が 0 / 1、enum が整数。D-ENG-59、D-ENG-60、D-ENG-61）を rapidyaml で読み、CPU のデータ（`RenderPipelineAssetDesc`）を返す。Default Volume Profile は `{fileID: 11400000, guid: <GUID>, type: 2}` で指す（`type` 2 は本体が YAML のアセット。D-ENG-61 (4)）。ファイルが無ければ既定値で作る。Asset は Core だけを参照する |
| Editor.Core | `Editor.Core/Inspector/RenderPipelineAssetInspectorViewModel.cs` | `RenderPipelineAssetInspectorViewModel` | S-10 の項目を並べる。値の変更はコマンドにして Undo に積み、ランタイムへ送る |
| Editor.Core | Render Pipeline Asset の場所（足す） | — | エディタも `Assets/Settings/` の 1 つ（`.renderpipeline`）を使う。無ければ既定値で書く（Unity と同じ YAML。`.meta` は `NativeFormatImporter`。D-ENG-59） |
| Editor | `Editor/Inspector/RenderPipelineAssetInspectorView.xaml` | — | S-10 の並びの画面。Default Volume Profile はアセット参照のフィールド（FR-INS-07） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/RenderPipelineAssetTests.cpp` | — | `.renderpipeline` を読んだ値がファイルに書いた値と一致すること、Toon の 2 つの bool の既定値が false であること、ファイルが無いときに既定値で作ることを確かめる |
| テスト | `Tests/Editor.Tests/Inspector/RenderPipelineAssetInspectorViewModelTests.cs` | — | 値の変更でメッセージが 1 件出て、Undo で戻ることを確かめる（L1） |
| テスト | `Tests/Editor.UiTests/Inspector/RenderPipelineAssetInspectorUiTests.cs` | — | S-10 の要素のうち、この要件で今ある要素の並びと名前を FlaUI で確かめる（L2） |

- Renderer Features の一覧の「Toon (MToon)」と「Surface Cache GI」は、それぞれ「セルルック、スキニング、アニメーション」と「Surface Cache GI」で足す。Upscaler Priority は「アップスケーラの選択」（FR-RND-08）で足す（§4 の S-10 の注、D-RND-08）。足す要件で、UI 自動化のテストの期待にも足す。
- Rendering Path、Depth Priming、HDR、Render Scale、Grading Mode、LUT Size は、値を持って保存し、画面に出すまで。動きにつなぐのは、それぞれの機能を作るとき。
- 「Toon: Receive SSAO / SSR」の判定は「GTAO と SSR」（FR-RND-07）で行う。この要件では値を持ち、保存して、画面に出すまで。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| S-10 の要素が並びと名前で存在する | `Tests/Editor.UiTests/` の FlaUI のテストで、Project で `Assets/Settings/` の Render Pipeline Asset を選び、今ある S-10 の要素の名前と並びを順に照らし合わせる（あとの要件で足す 3 つの要素は、足すときに期待に入れる）。画素は比べない | `Build/test-results.txt` の該当行 |
| （補助）既定値と往復 | C++ の `.renderpipeline` の読み込みと既定値（L1）、ViewModel テストと C# の保存と読み込みの往復（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- 影（CSM・シャドウアトラス）（FR-RND-04。Shadows の値の受け取り先）
- Volume のコア（FR-VOL-01。Default Profile）
- 型情報からの自動表示（FR-INS-03）、アセット参照フィールドの割り当て（FR-INS-07）、GUID と .meta（FR-PRJ-05）
- 全編集操作の Undo / Redo（FR-EDT-08）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 使う Render Pipeline Asset は、`Assets/Settings/` に 1 つだけ置き（D-ENG-52）、エディタとランタイムはそれを使う。無ければ既定値で作る。
2. S-10 のすべての項目を持って保存し、画面に出す。動きにつなぐのは Shadows と Default Volume Profile だけにし、残りはそれぞれの機能を作るときにつなぐ。Rendering Path の選択肢は Deferred だけ。
3. UI 自動化は、この要件で今ある要素だけを照らし合わせ、足す要件のときにテストの期待に足す。
