# FR-EDT-07 Unity 互換のショートカット

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、Q-VP-01（ランタイムが受けたキーのうちショートカットだけをエディタに返す）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（`Shortcut{chord}`、`FocusSelection`、テストだけの命令 `InjectInput{viewId, events}`）、[23_SceneView](../../仕様書/エディタ/23_SceneView.md) の S-05、D-EDT-16（`InjectInput` と `--test-mode`）、D-EDT-17 の (3)（F はショートカットとして返し、エディタが `FocusSelection` を送る）、D-ENG-52（ランタイム側は `Runtime/EditorLink/`）、D-TST-09、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5 から作った。ショートカットの変更は作らない（D-SCOPE-10）。

表の順（D-PH-14）で、この要件は行き先のコマンドがすべてそろったあとにある: ツールの切替（FR-EDT-05 の `ToolState`）、Undo / Redo（FR-EDT-08）、保存（FR-EDT-09）、F2・Ctrl+D・Delete（FR-HIE-04 の `HierarchyCommands`）、ビューポート（FR-SV-01）、入力の型と `InjectInput`（FR-SV-03 の `Core/Input`）。11 個の行を、すべてこの要件で判定する。

前の要件が作った最小の形を広げる（D-PH-17）: Scene View の子ウィンドウからの Ctrl+Z の転送と最小の `ShortcutDispatcher`（FR-SV-01）、F の転送と `FocusSelection` の送信（FR-SV-03）、入力の型（`Core/Input`）と `InjectInput`（FR-SV-03）。この要件では、それらを `ShortcutFilter` と `ShortcutMap` の上に載せ替え、11 個に広げる。

### 受け入れ条件（仕様書のまま）

ViewModel テスト（機械判定）。ビューポートにフォーカスがある状態:

1. ランタイムから届いた `Shortcut` メッセージが、エディタのコマンド（ツールの切替、Undo、保存など）を呼ぶ（ViewModel の L1）。
2. 統合テストで、ランタイムに入力メッセージ（Q / W / E / R、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S、WASD）を送ると、ショートカットは `Shortcut` としてエディタに返り、カメラ操作のキーは返らない。
3. UI 自動化で Scene View の子ウィンドウにフォーカスを置いてキーを送り、ツールと Undo の状態が変わる。

(3) が UI 自動化の道具でできるかは実装中に確かめて記録し、できなければ (1)(2) で判定して、実機のフォーカスの確認は最後の人の確認（L3）に回す。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Shortcuts/KeyChord.cs` | `SDEngine.Editor.Core.Shortcuts.KeyChord` | `"Ctrl+Z"`、`"Q"` の形の読み書き（`Shortcut` の `chord` と同じ書き方） |
| Editor.Core | `Shortcuts/ShortcutMap.cs` | `ShortcutMap` | 決まった 11 個（Q / W / E / R、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S）から `ICommand` への表。Q / W / E / R は `ToolState`、F は `FocusSelection` を送るコマンド、F2・Ctrl+D・Delete は `HierarchyCommands`、Ctrl+Z / Ctrl+Y は FR-EDT-08 の Undo / Redo のコマンド（入力の確定を先に行う）、Ctrl+S は FR-EDT-09 の `SaveService`。WPF のキー入力と `Shortcut` メッセージの両方がここを通る |
| Editor.Core | `Shortcuts/ShortcutDispatcher.cs`（FR-SV-01 で作った最小の形を広げる） | `ShortcutDispatcher` | `Shortcut` メッセージ（FR-EDT-03 の `RuntimeEventRouter` から受け取る）を `ShortcutMap` で引いて実行する（FR-SV-01 の Ctrl+Z だけ、FR-SV-03 の F だけの直接のつなぎを `ShortcutMap` に置き換える）。知らない `chord` は無視してログに書く |
| Editor.Core | `Shortcuts/FocusSelectionCommand.cs` | `FocusSelectionCommand` | 今の選択（`SelectionService`）があれば `FocusSelection{viewId}` を送る（D-EDT-17）。FR-SV-03 の F の送信をこのコマンドにまとめる。Hierarchy にフォーカスがあるときの F も同じコマンド |
| Editor | `MainWindow.xaml.cs`（変える） | `InputBindings` | `ShortcutMap` から `KeyBinding` を作る（Hierarchy などにフォーカスがあるときの道筋） |
| EditorLink | `Runtime/EditorLink/ShortcutFilter.h/.cpp` | `SDEngine::EditorLink::ShortcutFilter` | 入力（FR-SV-03 の `SDEngine::InputEvent`）を「ショートカット」「カメラのキー」「どちらでもない」に分ける。右ドラッグ中の W / A / S / D / Q / E はカメラのキー。右ドラッグ中でない Q / W / E / R と、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S はショートカットとして `Shortcut` を送る（S-05、D-EDT-17） |
| EditorLink | `Runtime/EditorLink/ViewHost.cpp`（FR-SV-01、FR-SV-03 で作った所を広げる） | — | `InputQueue`（FR-SV-03 の `Core/Input`）から取り出した入力をカメラ（FR-SV-03）より先に `ShortcutFilter` に通し、ショートカットはカメラに渡さない。FR-SV-01 の Ctrl+Z と FR-SV-03 の F の直接の転送は、`ShortcutFilter` に置き換える。`InjectInput`（FR-SV-03）で入れた入力も同じ道筋を通る |

- 入力の並びは、毎フレーム `clear()` して使い回し、定常状態でヒープを確保しない（D-ENG-37）。
- 入力の型の名前に `GetMessage`、`PostMessage` などを使わない（D-ENG-39）。

### 手順

1. `KeyChord`、`ShortcutMap`、`ShortcutDispatcher`、`FocusSelectionCommand` を作る。テストを先に書く（下の 1）。11 個の行き先をすべてつなぐ。
2. `MainWindow` の `InputBindings` を `ShortcutMap` から作る。
3. `ShortcutFilter` を作る。C++ のテストを先に書く（下の 2）。
4. 統合テスト（下の 3）を `Tests/Editor.UiTests/` に書く。入力は `--test-mode` で起動したランタイムに `InjectInput` で送る（D-EDT-16）。
5. UI 自動化（下の 4）を書き、子ウィンドウにキーを送れたかを記録する（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5）。転送を `ShortcutFilter` に載せ替えたあとも、FR-SV-01 の `SceneViewFocusUiTests`（受け入れ条件 4 の (2)）と FR-SV-03 の F の統合テストが通ることを確かめる。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// Tests/Editor.Tests/Shortcuts/ShortcutDispatcherTests.cs（受け入れ条件 1）
[Theory]
[InlineData("Q", TransformTool.Hand)]
[InlineData("W", TransformTool.Move)]
[InlineData("E", TransformTool.Rotate)]
[InlineData("R", TransformTool.Scale)]
public void ShortcutMessageFromRuntimeSwitchesTool(string chord, TransformTool expected)
{
    var tools = new ToolState(new FakeRuntimeChannel());
    var dispatcher = new ShortcutDispatcher(ShortcutMap.Create(tools, FakeCommands.All()));
    dispatcher.Handle(new Shortcut { Chord = chord });
    Assert.Equal(expected, tools.Current);
}

[Theory]
[InlineData("Ctrl+Z", "Undo")]
[InlineData("Ctrl+Y", "Redo")]
[InlineData("Ctrl+S", "Save")]
[InlineData("F2", "Rename")]
[InlineData("Ctrl+D", "Duplicate")]
[InlineData("Delete", "Delete")]
[InlineData("F", "FocusSelection")]
public void ShortcutMessageCallsItsCommand(string chord, string command)
{
    var commands = FakeCommands.All();
    new ShortcutDispatcher(ShortcutMap.Create(new ToolState(new FakeRuntimeChannel()), commands))
        .Handle(new Shortcut { Chord = chord });
    Assert.Equal(1, commands[command].ExecuteCount);
}

[Fact]
public void FocusSelectionCommandSendsFocusSelection() { /* 選択がある → FocusSelection が 1 つ。選択が無い → 送らない */ }
```

```cpp
// Tests/Runtime.Tests/EditorLink/ShortcutFilterTests.cpp（受け入れ条件 2 の判断の部分）
TEST_CASE("tool keys and F pressed outside a right drag are returned as shortcuts")
{
    SDEngine::EditorLink::ShortcutFilter filter;
    CHECK(filter.Classify(KeyDown('W')) == KeyRole::Shortcut);
    CHECK(filter.Classify(KeyDown('F')) == KeyRole::Shortcut);
    CHECK(filter.Classify(KeyDown('Z', Ctrl)) == KeyRole::Shortcut);
}

TEST_CASE("WASD Q E during a right drag are camera keys and are not returned")
{
    SDEngine::EditorLink::ShortcutFilter filter;
    filter.Classify(MouseDown(MouseButton::Right));
    for (const char key : {'W', 'A', 'S', 'D', 'Q', 'E'})
    {
        CHECK(filter.Classify(KeyDown(key)) == KeyRole::Camera);
    }
}
```

```csharp
// 3. Tests/Editor.UiTests/Shortcuts/ShortcutIntegrationTests.cs（受け入れ条件 2。--null-render と --test-mode のランタイム）
// InjectInput で Q / W / E / R、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S を送る → 同じ chord の Shortcut が順に返る。
// 右ボタンを押したまま W / A / S / D を送る → Shortcut は返らない。

// 4. Tests/Editor.UiTests/Shortcuts/ShortcutUiTests.cs（受け入れ条件 3）
// Scene View の子ウィンドウをクリック → "W" を送る → ツールバーの Move が選ばれた状態になる。
// 編集を 1 つしてから Ctrl+Z を送る → Edit メニューの Undo が使えなくなる（取り消す項目が無くなる）。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `Shortcut` がコマンドを呼ぶ | `ShortcutDispatcherTests`（11 個すべて） | `Build/test-log.txt` の xUnit の結果 |
| 2. ショートカットは返り、カメラのキーは返らない | `ShortcutFilterTests` と `ShortcutIntegrationTests` | `Build/test-log.txt` |
| 3. 子ウィンドウにフォーカスがあってもツールと Undo が変わる | `ShortcutUiTests`。送れなかったら、その事実を記録して (1)(2) で判定し、実機の確認は最後の人の確認（L3） | `Build/test-results.txt` の UI 自動化の行、送れたかの記録 |
| （載せ替えの確かめ）FR-SV-01 の 4 の (2) と FR-SV-03 の F | FR-SV-01 の `SceneViewFocusUiTests` と FR-SV-03 の統合テストを回し直す | 同上 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- FlaUI で、別プロセスの子ウィンドウにキーを送れるか（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5）。
- 子ウィンドウをクリックした後のフォーカスが不定なら、ショートカットの受け付けをエディタ側のフックにも持たせ、同じ入力を暫定値（案）50 ms 以内なら 1 回として扱う（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) 3.4 節の「埋め込みの対処の基準」）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 行き先のコマンドの順番の食い違いは、D-PH-14 の並べ替えで無くなった（この要件は FR-EDT-08、FR-EDT-09、FR-HIE-04、FR-SV-01 のあと）。11 個の行をすべてこの要件で判定する。
2. F も `Shortcut` として返し、エディタが `FocusSelection` を送る（Hierarchy にフォーカスがあるときと同じ道筋。D-EDT-17 の (3)）。
3. 統合テストでランタイムに入力を送るのは、テストだけの命令 `InjectInput{viewId, events}`。`--test-mode` で起動したランタイムだけが受け付け、Win32 の入力と同じ `InputQueue` に入れる（D-EDT-16。作るのは FR-SV-03）。
4. 統合テストは `Tests/Editor.UiTests/` に置く（D-TST-09）。
5. ショートカットの判定は静的ライブラリ `Runtime/EditorLink/` に置き、名前空間は `SDEngine::EditorLink`（D-ENG-52）。
6. Scene View の子ウィンドウからの Ctrl+Z の転送は FR-SV-01 で、F の転送と `Core/Input`、`InjectInput` は FR-SV-03 で最小の形を作ってある（D-PH-17）。この要件はそれを `ShortcutFilter` と `ShortcutMap` の上に載せ替えて広げる。
