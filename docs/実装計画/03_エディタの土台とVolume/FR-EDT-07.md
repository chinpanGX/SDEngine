# FR-EDT-07 Unity 互換のショートカット

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、Q-VP-01（ランタイムが受けたキーのうちショートカットだけをエディタに返す）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（メッセージの形式。`Shortcut{chord}`）、[23_SceneView](../../仕様書/エディタ/23_SceneView.md) の S-05、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5 から作った。ショートカットの変更は作らない（D-SCOPE-10）。

ショートカットの行き先のコマンドの多くは、この表より後で作る（Undo / Redo は FR-EDT-08、F2・Ctrl+D・Delete は FR-HIE-04、ビューポートは FR-SV-01、保存は 05 の FR-EDT-09）。扱いは「確認したいこと」の 1。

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
| Editor.Core | `Shortcuts/ShortcutMap.cs` | `ShortcutMap` | 決まった 11 個（Q / W / E / R、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S）から `ICommand` への表。WPF のキー入力と `Shortcut` メッセージの両方がここを通る |
| Editor.Core | `Shortcuts/ShortcutDispatcher.cs` | `ShortcutDispatcher` | `Shortcut` メッセージ（FR-EDT-03 の `RuntimeEventRouter` から受け取る）を `ShortcutMap` で引いて実行する。知らない `chord` は無視してログに書く |
| Editor | `MainWindow.xaml.cs`（変える） | `InputBindings` | `ShortcutMap` から `KeyBinding` を作る（Hierarchy などにフォーカスがあるときの道筋） |
| Core | `Core/Input.h/.cpp` | `SDEngine::InputEvent`、`InputQueue` | キー、マウスのボタン、移動、ホイールの入力。ウィンドウスレッド（FR-SV-01）で積み、メインスレッドがフレームの先頭で取り出す。カメラ（FR-SV-03）とギズモ（FR-SV-05）も使う |
| Runtime.exe | `EditorView/ShortcutFilter.h/.cpp`（置き場所は「確認したいこと」の 5） | `ShortcutFilter` | 入力を「ショートカット」「カメラのキー」「どちらでもない」に分ける。右ドラッグ中の W / A / S / D / Q / E はカメラのキー。右ドラッグ中でない Q / W / E / R と、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S はショートカットとして `Shortcut` を送る（S-05）。F は「確認したいこと」の 2 |

- 入力の並びは、毎フレーム `clear()` して使い回し、定常状態でヒープを確保しない（D-ENG-37）。
- 入力の型の名前に `GetMessage`、`PostMessage` などを使わない（D-ENG-39）。

### 手順

1. `KeyChord`、`ShortcutMap`、`ShortcutDispatcher` を作る。テストを先に書く（下の 1）。ツールの切替（`ToolState`、FR-EDT-05）につなぐ。
2. `MainWindow` の `InputBindings` を `ShortcutMap` から作る。
3. `Core/Input` と `ShortcutFilter` を作る。C++ のテストを先に書く（下の 2）。
4. 統合テスト（下の 3）を書く。ランタイムに入力を送る方法は「確認したいこと」の 3、置き場は「確認したいこと」の 4。
5. Scene View（FR-SV-01）ができたら、UI 自動化（下の 4）を書き、子ウィンドウにキーを送れたかを記録する（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5）。
6. 後の要件のコマンド（Undo、複製、削除、リネーム、保存）は、その要件で `ShortcutMap` につなぎ、テスト 1 に 1 行足す。
7. `Tests\RunTests.bat` を Debug と Release で通す。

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

[Fact]
public void CtrlZShortcutMessageCallsUndo()  // FR-EDT-08 のときに足す。Ctrl+S は FR-EDT-09 のときに足す
{
    var commands = FakeCommands.All();
    new ShortcutDispatcher(ShortcutMap.Create(new ToolState(new FakeRuntimeChannel()), commands))
        .Handle(new Shortcut { Chord = "Ctrl+Z" });
    Assert.Equal(1, commands.Undo.ExecuteCount);
}
```

```cpp
// Tests/Runtime.Tests/EditorView/ShortcutFilterTests.cpp（受け入れ条件 2 の判断の部分）
TEST_CASE("tool keys pressed outside a right drag are returned as shortcuts")
{
    SDEngine::ShortcutFilter filter;
    CHECK(filter.Classify(KeyDown('W')) == KeyRole::Shortcut);
    CHECK(filter.Classify(KeyDown('Z', Ctrl)) == KeyRole::Shortcut);
}

TEST_CASE("WASD Q E during a right drag are camera keys and are not returned")
{
    SDEngine::ShortcutFilter filter;
    filter.Classify(MouseDown(MouseButton::Right));
    for (const char key : {'W', 'A', 'S', 'D', 'Q', 'E'})
    {
        CHECK(filter.Classify(KeyDown(key)) == KeyRole::Camera);
    }
}
```

```csharp
// 統合テスト（受け入れ条件 2。置き場は「確認したいこと」の 4）
// Runtime.exe を起動してつなぎ、Q / W / E / R、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S を送る → 同じ chord の Shortcut が順に返る。
// 右ボタンを押したまま W / A / S / D を送る → Shortcut は返らない。

// Tests/Editor.UiTests/ShortcutUiTests.cs（受け入れ条件 3。FR-SV-01、FR-EDT-08 のあと）
// Scene View の子ウィンドウをクリック → "W" を送る → ツールバーの Move が選ばれた状態になる。
// 編集を 1 つしてから Ctrl+Z を送る → Edit メニューの Undo が無効になる（取り消す項目が無くなる）。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `Shortcut` がコマンドを呼ぶ | `ShortcutDispatcherTests`（行き先のコマンドができた順に行を足す） | `Build/test-log.txt` の xUnit の結果 |
| 2. ショートカットは返り、カメラのキーは返らない | `ShortcutFilterTests` と統合テスト | `Build/test-log.txt` |
| 3. 子ウィンドウにフォーカスがあってもツールと Undo が変わる | `ShortcutUiTests`。送れなかったら、その事実を記録して (1)(2) で判定し、実機の確認は最後の人の確認（L3） | `Build/test-log.txt`、送れたかの記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- FlaUI で、別プロセスの子ウィンドウにキーを送れるか（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5）。
- 子ウィンドウをクリックした後のフォーカスが不定なら、ショートカットの受け付けをエディタ側のフックにも持たせ、同じ入力を暫定値（案）50 ms 以内なら 1 回として扱う（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) 3.4 節の「埋め込みの対処の基準」）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **行き先のコマンドが後で作られること（順番の食い違い）。** Ctrl+S の保存（FR-EDT-09）は 05 にあり、03 では受け入れ条件 (1) の「保存」が確かめられない。F2・Ctrl+D・Delete（FR-HIE-04）、Undo（FR-EDT-08）、ビューポート（FR-SV-01）も、この表より後。おすすめ: FR-EDT-07 では表と転送の仕組みを作り、判定は FR-HIE-04 のあと（03 の自分の分の最後）に行う。Ctrl+S の行は FR-EDT-09 で判定する。それまで状態は「実装済み・未検証」にし、補足に理由を書く。
2. **F（選択物にフォーカス）の扱い。** 22 の要件は F をショートカットに数え、23 の S-05 はカメラの操作に並べている。メッセージの一覧には、エディタからランタイムへの `FocusSelection` がある。おすすめ: F も `Shortcut` として返し、エディタが `FocusSelection` を送る（Hierarchy にフォーカスがあるときと同じ道筋にする）。
3. **統合テストでランタイムに入力を送る方法。** メッセージの一覧（21 3.4 節。C §3 が初版）に、入力を送るメッセージが無い。FR-SV-03、FR-SV-05 も同じものが要る。おすすめ: テスト用の制御のコマンド `InjectInput{viewId, events}` を C++ のメッセージの登録（U-14）に足し、ランタイムは Win32 の入力と同じ `InputQueue` に入れる。
4. **統合テスト（L2-i）の置き場。** [40_検証](../../仕様書/品質/40_検証.md) §3.6 は UI 自動化を `Tests/Editor.UiTests/` に置くと決め、統合テストも L2 と書くが、同じプロジェクトかは書いていない（FR-EDT-13 の「確認したいこと」の 3 と同じ問い）。おすすめ: FR-EDT-13 のおすすめと同じく `Tests/Editor.UiTests/` に置く。
5. **ランタイムのエディタ用の処理（ショートカットの判定、ビュー、カメラ、ピッキング、ギズモ）の C++ の置き場所と名前空間。** [project-structure](../../project-structure.md) は Runtime.exe を「ほぼ main と通信の受け口だけ」とし、exe の中のコードは doctest の exe からリンクできない。おすすめ: FR-EDT-01 の「確認したいこと」の 1（通信のコードの置き場所）と一緒に決める。案は Runtime.exe の `EditorView/` に置いて同じ `.cpp` をテストの exe にも入れる形か、静的ライブラリに分ける形。
