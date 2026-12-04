# FR-DBG-12 Rendering Debugger のゲーム画面上のオーバーレイ

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2）、Q-DBG-03、D-DBG-07、D-ENG-08、D-ENG-37、D-ENG-42、D-EDT-16、[29_RenderingDebugger](../../仕様書/エディタ/29_RenderingDebugger.md) §3.5、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §3.4、[coding-style](../../rules/coding-style.md) から作った。任意で、完成の定義に入らない。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。登録の仕組みは「Rendering Debugger の登録の仕組み」（FR-DBG-01）の `IDebugPanel`（`Describe`、`WriteValues`、`SetWidget`、`Invoke`）、`DebugWidgetKind`、`DebugPanels`、`WriteDebugPanelDefinitions()`、`DebugPanelService`、エディタ側の `RenderingDebuggerViewModel` と `DebugWidgetViewModelFactory` を使う。入力の注入は「Scene View のカメラ操作」（FR-SV-03）の `InjectInput{viewId, events}` と `InputInjector`（`--test-mode` のときだけ）、ImGui の窓は「ビューポート内オーバーレイ表示」（FR-SV-02）の `RenderPipeline/ImGui/StatsOverlay` と同じ置き方にした。

### 受け入れ条件（仕様書のまま）

(a) 登録の一覧から作った ImGui の要素の数と名前が、エディタの Rendering Debugger の ViewModel と一致する（CPU テスト）。(b) オーバーレイで値を変えると、エディタで変えたときと同じ登録の値が変わる（統合テスト。入力は `InjectInput` で送る）。(c) オーバーレイを出していないときは画面が変わらない（既存の画像テストの golden が通る）

要件: Rendering Debugger のパネルを、ゲーム画面の上のオーバーレイとしても出す。Dear ImGui で、エディタの Rendering Debugger と同じ登録内容（FR-DBG-01）を描く。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/ImGui/DebugOverlayLayout.h/.cpp` | `SDEngine::RenderPipeline::DebugOverlayLayout`、`DebugOverlayElement`、`BuildDebugOverlayLayout()` | 登録の一覧の定義（`WriteDebugPanelDefinitions()` が出すものと同じ中身）から、パネル（タブ）ごとの要素の並び（名前、`DebugWidgetKind`、`meta` の min / max、enum の選択肢）を作る。ImGui を呼ばない（CPU テストの対象）。定義の `revision` が変わったときだけ作り直す |
| RenderPipeline | `RenderPipeline/ImGui/DebugOverlay.h/.cpp` | `SDEngine::RenderPipeline::DebugOverlay` | `DebugOverlayLayout` の要素を Dear ImGui のウィジェットに置き換えて描く（決めたこと 3 の対応表）。値は `IDebugPanel::WriteValues` で読み、変更は Core の `DebugPanels` の共通の関数（`ApplySetWidget()`、`ApplyInvoke()`）に渡す。`DebugPanelService`（EditorLink）を呼ばず、Scene も参照しない（[cpp-runtime](../../rules/cpp-runtime.md) の依存の向き） |
| Core | `Runtime/Core/DebugPanel.h/.cpp`（FR-DBG-01 で作ったもの。足す） | `DebugPanels::ApplySetWidget()`、`DebugPanels::ApplyInvoke()` | `DebugPanelService::HandleSetWidget`、`HandleInvoke` にある、登録の値を変える部分（`Find` と `IDebugPanel::SetWidget`、`Invoke`）を、Core の `DebugPanels` に移す。RenderPipeline は EditorLink に依存できないため（cpp-runtime の依存の向き）。オーバーレイもエディタも、この 2 つの関数を通る（同じ値が変わることを保つ）。オーバーレイで変えたあとの値は、購読中のエディタに `DebugValues` で届く |
| EditorLink | `Runtime/EditorLink/DebugPanelService.h/.cpp`（FR-DBG-01 で作ったもの。変える） | `HandleSetWidget`、`HandleInvoke` | 本文を読んだあと、Core の `DebugPanels::ApplySetWidget()`、`ApplyInvoke()` を呼ぶ。受け取れないときの警告のログは今のまま残す |
| RenderPipeline | ImGui のパス（パス 17。D-RND-01）と `StatsOverlay` の置き方（FR-SV-02。変える） | — | オーバーレイが有効なとき、Game View のビューの ImGui に重ねて描く（D-ENG-08）。Scene View には出さない（決めたことの 1）。無効なときは `DebugOverlay` を呼ばない（画面が変わらない。(c)） |
| Core | `Core/Input`（FR-SV-03 で作ったもの）、Game View の入力 | — | Game View のビューで Ctrl+Backspace を受けたら、オーバーレイの表示を切り替える（D-DBG-07。Unity と同じ）。表示中は、ImGui がキーとマウスを取ったとき、再生中の入力（FR-PLAY-01 の `PlayInput`）に渡さない |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `DebugSetOverlay{viewId, visible}`（cmd）、`DebugOverlayChanged{viewId, visible}`（evt） | エディタのメニューからの ON / OFF と、Ctrl+Backspace で変わったことをエディタへ返す（決めたこと 4）。[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §3.4 のメッセージの一覧に無いので、実装者は報告し、進める役が `main` で仕様書に足す（D-PH-62） |
| Editor.Core | `Debugger/RenderingDebuggerViewModel.cs`（FR-DBG-01 で作ったもの。足す） | `IsOverlayVisible`、`ToggleOverlayCommand` | メニューの「ゲーム画面に重ねる」。`DebugSetOverlay` を送り、`DebugOverlayChanged` でチェックを合わせる |
| Editor | `Debugger/RenderingDebuggerPanel.xaml`（足す） | — | メニューの項目（チェック付き） |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（デモ v1 FR-DEMO-01 で作ったもの。足す）、`App/HeadlessRun.cpp`、`App/FrameLoop.cpp`、`App/DebugTools.cpp`（`main.cpp` は分けた。D-PH-53） | — | `--dump-debug-overlay <出力>`: `App/HeadlessRun.cpp` で、登録の一覧の定義と、`BuildDebugOverlayLayout` の要素の並びを 1 つの JSON に書いて終わる（GPU を使わない。`--null-render` と同じく描かない）。`--debug-overlay`: 起動時にオーバーレイを出す（`App/FrameLoop.cpp`、`App/DebugTools.cpp`）。名前は [40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に無いので、実装者は報告し、進める役が `main` で仕様書に足す（D-PH-62） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DebugOverlayLayoutTests.cpp` | — | `DummyDebugPanel`（FR-DBG-01）の定義から作った要素の数、名前、種類（CPU） |
| テスト | `Tests/Editor.Tests/Debugger/DebugOverlayParityTests.cs` | — | (a)。`Runtime.exe --dump-debug-overlay` の JSON を読み、定義から `RenderingDebuggerViewModel` を作り、ViewModel の要素の数と名前が JSON の要素の並びと一致すること（決めたこと 5） |
| テスト | `Tests/Editor.UiTests/Debugger/DebugOverlayIntegrationTests.cs` | — | (b)。`--test-mode` の Runtime.exe に、`InjectInput` で Ctrl+Backspace とキーの操作を送り、`DummyDebugPanel` の bool の値が変わることを `DebugValues` で確かめる。別の実行で、エディタからの `DebugSetWidget` で同じ値を変え、同じ `DebugValues` になることを確かめる（決めたこと 6） |
| テスト | `Tests/Runtime.Tests/Scene/DebugOverlayAllocationTests.cpp`、または NFR-11 の専用のスクリプト（D-TST-24） | — | オーバーレイを出したまま、定常状態で毎フレームのヒープ確保が 0 |

- 毎フレームの処理なので、定常状態でヒープを確保しない。ラベルは `DebugOverlayLayout` を作るときに作った文字列を渡すか、`"%.*s"` で渡す（D-ENG-37、D-ENG-42、NFR-11）。Release でオーバーレイを有効にし（`--debug-overlay`）、NFR-11 の専用のスクリプトで確かめる。まとまりの終わりに、Release の exe で回す（D-TST-24）。

### 手順

1. `DebugPanelService` から、登録の値を変える部分を Core の `DebugPanels::ApplySetWidget`、`ApplyInvoke` に移す。FR-DBG-01 のテストが通ることを確かめる。
2. `DebugOverlayLayout` と `BuildDebugOverlayLayout` を作る。テストを先に書く（下の 1）。
3. `--dump-debug-overlay` を足し、C# の `DebugOverlayParityTests` を書いて通す（下の 2）。
4. `DebugOverlay` と ImGui の描画、Ctrl+Backspace、Game View だけに出す処理を作る。
5. `DebugSetOverlay`、`DebugOverlayChanged` と、エディタのメニューを作る。
6. `DebugOverlayIntegrationTests` を書いて通す（下の 3）。
7. 要件の動作検証では、関係するプロジェクトのビルドと、受け入れ条件のテストだけを Debug で回す（D-PH-50）。既存の画像テストが元の候補のまま通ること（(c)）は、まとまりの終わりの全体の `RunTests.bat` で確かめる。`--debug-overlay` を付けた NFR-11 は、まとまりの終わりに Release の exe で専用のスクリプトを回して確かめる（D-TST-24）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/DebugOverlayLayoutTests.cpp
TEST_CASE("overlay layout lists every registered widget with its name and kind")
{
    using namespace SDEngine;
    const nlohmann::json definitions = WriteDebugPanelDefinitions(Tests::MakeDummyDebugPanels());   // DummyDebugPanel だけ
    const RenderPipeline::DebugOverlayLayout layout = RenderPipeline::BuildDebugOverlayLayout(definitions);
    REQUIRE(layout.panels.size() == 1);
    const auto& elements = layout.panels[0].elements;
    REQUIRE(elements.size() == Tests::kDummyDebugPanelWidgetCount);
    for (size_t index = 0; index < elements.size(); ++index)
    {
        CHECK(elements[index].name == Tests::kDummyDebugPanelWidgets[index].name);
        CHECK(elements[index].kind == Tests::kDummyDebugPanelWidgets[index].kind);
    }
}

TEST_CASE("overlay layout is rebuilt only when the definition revision changes")
{
    // 同じ revision で 2 回作ると要素の並びのメモリを使い回し（確保が 0）、MarkChanged() のあとは作り直すことを確かめる
}
```

```csharp
// Tests/Editor.Tests/Debugger/DebugOverlayParityTests.cs
[Fact]
public void OverlayElementsMatchRenderingDebuggerViewModel()
{
    // Runtime.exe --null-render --dump-debug-overlay <一時ファイル> を実行し、JSON の definitions から
    // RenderingDebuggerViewModel を作る。パネルごとに、ViewModel の要素の名前の並びと、JSON の overlayElements の名前の並びが
    // 同じで、数も同じであることを確かめる
}
```

```csharp
// Tests/Editor.UiTests/Debugger/DebugOverlayIntegrationTests.cs
[Fact]
public async Task ChangingAValueFromTheOverlayChangesTheSameRegisteredValueAsTheEditor()
{
    // 1 回目: --test-mode で起動し、DummyDebugPanel を DebugSubscribe する。InjectInput で Ctrl+Backspace（表示）、
    //         Tab（最初の bool に移る）、Space（切り替える）を送り、DebugValues の bool が反転するのを待つ。
    // 2 回目: 起動し直し、エディタと同じ DebugSetWidget で同じ bool を反転させ、DebugValues の値が 1 回目と同じになることを確かめる。
    // DebugOverlayChanged{visible: true} が届くことも確かめる
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) 登録した要素の数と名前 | `DebugOverlayLayoutTests`（L1）と `DebugOverlayParityTests`（L1。C#）で、登録の一覧から作った ImGui の要素の数と名前を、エディタの Rendering Debugger の ViewModel と照合する | `Build/test-log.txt`、`Build/test-results.txt` |
| (b) 値の変更 | `DebugOverlayIntegrationTests`: Ctrl+Backspace で表示し、`InjectInput` で値を変える。エディタで変えたときと同じ登録の値が変わる | `Build/test-results.txt` の統合テストの行 |
| (c) 非表示時の画像 | オーバーレイを出さず、既存の画像テストが元の候補（承認後は golden）で通る | `Build/test-results.txt` |
| （共通）ヒープ確保 0 | `--debug-overlay` を付けた NFR-11 の専用のスクリプト（Release の exe。まとまりの終わり。D-TST-24） | 専用のスクリプトの出力 |

### 先に要るもの

- Rendering Debugger の登録の仕組み（FR-DBG-01）
- ビューポート内オーバーレイ表示（FR-SV-02。ImGui の置き方）、Scene View のカメラ操作（FR-SV-03。`InjectInput`）
- Game View（FR-GV-01）、再生中の入力の受け取り（FR-PLAY-01。ImGui が入力を取ったときに渡さない）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 実装で確かめること

- ImGui のキーボードの操作（`ImGuiConfigFlags_NavEnableKeyboard`）で、Tab と Space で最初の bool に届くか。届かなければ、テストは要素の矩形（`DebugOverlay` が描いたときに残す）をクリックする形にする（決めたこと 6 の形のまま、送る入力だけを変える）。
- `Table`、`LineGraph`、`RenderGraphMatrix` の ImGui での見え方（`RenderGraphMatrix` は ImGui の表で R / W / RW の文字を並べる。決めたこと 3）。
- Ctrl+Backspace が、Game View の子ウィンドウ（エディタに埋め込み。Q-VP-07）に届くか。

### 決めたこと（2026-11-22）

1. オーバーレイは Game View だけに出し、Rendering Debugger のウィンドウのメニューから ON / OFF する（D-PH-15）。
2. オーバーレイを作る（D-PH-22）。Ctrl+Backspace で出し入れし、登録内容・入力・非表示時の画像を検証する（D-DBG-07）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: `DebugWidgetKind` と ImGui のウィジェットの対応は、`Enum` → `Combo`、`Bool` → `Checkbox`、`Int` → `DragInt`（`meta` の min / max があれば `SliderInt`）、`Float` → `DragFloat`（同じく `SliderFloat`）、`Button` → `Button`、`ReadOnlyValue` → `Text`、`Table` → `BeginTable`、`LineGraph` → `PlotLines`、`RenderGraphMatrix` → R / W / RW の文字の表にし、`DebugOverlay.cpp` の 1 つの switch に置く。理由: 種類を足すときに 1 か所に 1 行足すだけで済み、要素の数と名前はどの種類でもエディタと同じになる。
4. 自己解決（D-PH-31）: エディタのメニューからの ON / OFF は、新しいコマンド `DebugSetOverlay{viewId, visible}` で送り、Ctrl+Backspace で変わったときはイベント `DebugOverlayChanged{viewId, visible}` で返す。表示の状態はランタイムのビューごとに持ち、保存しない。理由: エディタとランタイムのどちらで切り替えても状態が 1 つにそろい、ビューを足しても `viewId` で済む。
5. 自己解決（D-PH-31）: (a) の照合は、Runtime.exe の `--dump-debug-overlay <出力>` が書く 1 つの JSON（定義と、オーバーレイの要素の並び）を C# のテストが読み、同じ定義から作った ViewModel と比べる形にする。理由: C++ と C# の 2 つの側を同じ定義から作って比べられ、GPU もエディタの画面も要らない CPU のテストのままで済む。
6. 自己解決（D-PH-31）: (b) の統合テストは、`InjectInput` で Ctrl+Backspace、Tab、Space を送り、`DummyDebugPanel` の最初の bool を変える。変わったことは購読した `DebugValues` で読み、エディタからの `DebugSetWidget` で変えた結果と比べる。理由: 画面の座標に頼らず、新しい問い合わせのメッセージも要らない。

### 決めたこと（2026-12-04。利用者の決定）

7. オーバーレイを出しているあいだ、読み取り専用の値（FPS やメモリなど）を一定の間隔で読み直す（D-DBG-09）。値は、決まった大きさのバッファへ `std::to_chars` などで書き出し、定常状態で毎フレームのヒープ確保をしない（NFR-11）。`DebugValueWriter` と `IDebugPanel` を、確保しない形に変える。間隔は実装で決め、この節に書き足す。
