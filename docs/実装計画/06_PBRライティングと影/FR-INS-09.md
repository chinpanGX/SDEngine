# FR-INS-09 Render Pipeline Asset の Inspector

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、§4 の S-10 とその注）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Default Profile の置き場所と中身）、[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 の注（Toon: Receive SSAO / SSR）、D-RG-05、[csharp-editor](../../rules/csharp-editor.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

UI 自動化（FlaUI）: S-10 の要素が、この仕様書の S-10 の図（02 の S-10 に、Default Volume Profile と Toon: Receive SSAO / SSR を足したもの）の並びと名前で存在する（画素は判定しない）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/RenderPipelineAsset.h/.cpp` | `SDEngine::RenderPipeline::RenderPipelineAsset` | S-10 の値（Rendering、Quality、Shadows、Post-processing、Default Volume Profile、Toon: Receive SSAO / SSR、Renderer Features の一覧）をランタイムで持つ。Shadows の値は影（FR-RND-04）の `ShadowSettings` に渡す。Toon の 2 つの bool は既定 false |
| Asset | `Asset/RenderPipelineAssetLoader.h/.cpp` | `SDEngine::Asset::LoadRenderPipelineAsset()` | Render Pipeline Asset のファイル（JSON）を読む。GUID で Default Volume Profile を指す |
| Editor.Core | `Editor.Core/Inspector/RenderPipelineAssetInspectorViewModel.cs` | `RenderPipelineAssetInspectorViewModel` | S-10 の項目を並べる。値の変更はコマンドにして Undo に積み、ランタイムへ送る |
| Editor | `Editor/Inspector/RenderPipelineAssetInspectorView.xaml` | — | S-10 の並びの画面。Default Volume Profile はアセット参照のフィールド（FR-INS-07） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/RenderPipelineAssetTests.cpp` | — | JSON の往復と、Toon の 2 つの bool の既定値が false であることを確かめる |
| テスト | `Tests/Editor.Tests/Inspector/RenderPipelineAssetInspectorViewModelTests.cs` | — | 値の変更でメッセージが 1 件出て、Undo で戻ることを確かめる（L1） |
| テスト | `Tests/Editor.UiTests/Inspector/RenderPipelineAssetInspectorUiTests.cs` | — | S-10 の要素の並びと名前を FlaUI で確かめる（L2） |

- Renderer Features の一覧の「Toon (MToon)」と「Surface Cache GI」は、それぞれ「セルルック、スキニング、アニメーション」と「Surface Cache GI」で足す。Upscaler Priority は「アップスケーラの選択」（FR-RND-08）で足す（§4 の S-10 の注、D-RND-08）。
- 「Toon: Receive SSAO / SSR」の判定は「GTAO と SSR」（FR-RND-07）で行う。この要件では値を持ち、保存して、画面に出すまで。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| S-10 の要素が並びと名前で存在する | `Tests/Editor.UiTests/` の FlaUI のテストで、Project で Render Pipeline Asset を選び、S-10 の要素の名前と並びを順に照らし合わせる。画素は比べない | `Build/test-results.txt` の該当行 |
| （補助）既定値と往復 | C++ の JSON の往復と既定値（L1）、ViewModel テスト（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- 影（CSM・シャドウアトラス）（FR-RND-04。Shadows の値の受け取り先）
- Volume のコア（FR-VOL-01。Default Profile）
- 型情報からの自動表示（FR-INS-03）、アセット参照フィールドの割り当て（FR-INS-07）、GUID と .meta（FR-PRJ-05）
- 全編集操作の Undo / Redo（FR-EDT-08）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **使う Render Pipeline Asset をどう決めるか。** Project Settings は作らない（D-SCOPE-13）ので、どのファイルが使われるかが決まっていない。Volume のコア（FR-VOL-01）の Default Profile もこのアセットから引く。おすすめ: `Assets/` の決まった場所に 1 つだけ置き、エディタとランタイムはそれを使う。無ければ既定値で作る。
2. **この要件の時点で、ランタイムの動きにつなぐ項目。** S-10 には、まだ機能が無い項目（Rendering Path、Depth Priming、HDR、Render Scale、Grading Mode、LUT Size）がある。おすすめ: すべての項目を持って保存し、画面に出す。動きにつなぐのは、今ある Shadows と Default Volume Profile だけにし、残りはそれぞれの機能を作るときにつなぐ。Rendering Path の選択肢は Deferred だけにする。
3. **UI 自動化で照らし合わせる要素。** S-10 の図には、あとの要件で足す要素（Upscaler Priority、Renderer Features の 2 行）がある。おすすめ: この要件では、今ある要素だけを照らし合わせ、足す要件のときにテストの期待に足す。
