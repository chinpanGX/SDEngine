# FR-EDT-08 全編集操作の Undo / Redo

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、D-EDT-03、D-EDT-10（Undo はエディタ側の C# のコマンド。ドラッグは 1 回にまとめる）、Q-EDT-12（テキストは確定で 1 回、複数選択の削除とギズモは 1 回）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の「編集の流れ」（自分のデータに反映して Undo に積み、変更をランタイムへ送る）から作った。エディタのデータ（`SceneDocument`、`ComponentData`）は FR-ECS-06、ランタイムへの送信は FR-EDT-03 のもの（どちらも表で前にある）。

Ctrl+Z / Ctrl+Y のキーは「Unity 互換のショートカット」（FR-EDT-07）でつなぐ（表で後にある。Scene View の子ウィンドウからの Ctrl+Z だけは、FR-SV-01 が最小の形で `UndoCommands` につなぐ。D-PH-17）。この要件では Edit メニュー（FR-EDT-05）の Undo / Redo をつなぎ、キーからも同じ `UndoCommands` を呼べるようにしておく。

### 受け入れ条件（仕様書のまま）

1. コマンド単位の C# テスト（Undo / Redo の往復）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Undo/IUndoableCommand.cs` | `SDEngine.Editor.Core.Undo.IUndoableCommand` | `Name`、`Do()`、`Undo()`。コマンドはエディタのデータだけを変える |
| Editor.Core | `Undo/UndoStack.cs` | `UndoStack` | `Execute(command)`、`Undo()`、`Redo()`、`CanUndo`、`CanRedo`、`Changed` イベント。新しいコマンドを積んだら Redo の並びを捨てる。履歴の上限は置かない。トランザクションが開いている間の `Undo()` と `Redo()` は何もしない |
| Editor.Core | `Undo/UndoTransaction.cs` | `UndoTransaction` | `UndoStack.BeginTransaction(name)` が返す。ドラッグ中の途中の変更はデータに反映するが Undo に積まず、`Commit()` で「開始の値 → 最後の値」の 1 項目を積む。`Cancel()` は開始の値に戻し、何も積まない（ギズモの取りやめ。FR-SV-05、FR-EDT-15） |
| Editor.Core | `Undo/CompositeCommand.cs` | `CompositeCommand` | 複数のコマンドを 1 回の Undo にする（複数選択の削除、複製など）。Undo は逆の順で戻す |
| Editor.Core | `Undo/SetFieldsCommand.cs` | `SetFieldsCommand` | 1 つのエンティティの 1 つのコンポーネントの、複数のフィールドを前の値から新しい値へ変える。Inspector（FR-INS-03）、ギズモ（FR-SV-05）、リネーム（FR-HIE-04）が使う |
| Editor.Core | `Undo/UndoCommands.cs` | `UndoCommands`、`IPendingInputCommitter` | `UndoCommand` と `RedoCommand`（`ICommand`）。実行の最初に `IPendingInputCommitter.Commit()` で入力中の文字を確定し、そのあとで `UndoStack.Undo()` / `Redo()` を呼ぶ。Edit メニューと、FR-EDT-07 の Ctrl+Z / Ctrl+Y が同じものを使う |
| Editor | `Shell/FocusedTextCommitter.cs` | `FocusedTextCommitter : IPendingInputCommitter` | フォーカスのある `TextBox` の結び付けを `UpdateSource()` で確定する |
| Editor | `Themes/ControlStyles.xaml`（変える） | `TextBox` の暗黙のスタイル | `IsUndoEnabled="False"`（WPF の `TextBox` の自分の取り消しを切る） |
| Editor.Core | `Shell/MainMenuViewModel.cs`（変える） | — | Edit メニューの Undo / Redo（FR-EDT-05 の `IShellCommands`）を `UndoCommands` に差し替える |

- ランタイムへの送信は、データの変更から FR-EDT-03 の仕組みが作る（Do も Undo も Redo も、同じ道筋で送る）。コマンドは通信を知らない。道筋は、コマンドが FR-ECS-06 の `SceneDocument` の変更の API を呼ぶ → `SceneDocument.Changed` → FR-EDT-03 の `EditCommandBuilder` → FR-EDT-05 の `IRuntimeChannel`。
- ランタイムが止まっていても Undo と Redo はできる（U-12）。
- テキストの入力は、確定（Enter かフォーカスが外れたとき）で 1 つの `SetFieldsCommand` にする（Q-EDT-12）。入力欄の作りは Inspector（FR-INS-03）と Hierarchy のリネーム（FR-HIE-04）で行う。
- ギズモのドラッグ中はランタイムがマウスをキャプチャする（Q-VP-06）ので、トランザクション中の Undo は実際にはほとんど起きない。

### 手順

1. `IUndoableCommand`、`UndoStack` を作る。テストを先に書く（下の 1、2）。
2. `SetFieldsCommand` を作る（下の 3）。
3. `UndoTransaction` を作る（下の 4、5、8）。
4. `CompositeCommand` を作る（下の 6）。
5. `UndoCommands` と `FocusedTextCommitter` を作り、`TextBox` の取り消しを切る（下の 9）。
6. Edit メニューをつなぎ、FR-EDT-05 のテストに行を足す。
7. 送信の確認（下の 7）を、FR-EDT-03 の偽の送信先で書く。
8. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Undo/`）

```csharp
public sealed class UndoStackTests
{
    // 1. Undo と Redo の往復
    [Fact]
    public void UndoAndRedoRestoreFieldValues()
    {
        var (document, cube) = TestScenes.OneEntity();
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(1, 2, 3))));
        stack.Undo();
        Assert.Equal(Vec3(0, 0, 0), document.Transform(cube).Position);
        stack.Redo();
        Assert.Equal(Vec3(1, 2, 3), document.Transform(cube).Position);
    }

    // 2. 新しいコマンドで Redo が消える
    [Fact]
    public void NewCommandClearsRedo()
    {
        var stack = new UndoStack();
        stack.Execute(new CountingCommand());
        stack.Undo();
        stack.Execute(new CountingCommand());
        Assert.False(stack.CanRedo);
    }

    // 4. ドラッグは 1 回の Undo
    [Fact]
    public void DragTransactionBecomesOneUndoEntry()
    {
        var (document, cube) = TestScenes.OneEntity();
        var stack = new UndoStack();
        using (var drag = stack.BeginTransaction("Move"))
        {
            for (var i = 1; i <= 10; ++i)
            {
                drag.Apply(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(i, 0, 0))));
            }
            drag.Commit();
        }
        Assert.Equal(1, stack.UndoCount);
        stack.Undo();
        Assert.Equal(Vec3(0, 0, 0), document.Transform(cube).Position);
    }

    // 5. 取りやめは値を戻し、何も積まない
    [Fact]
    public void CancelledTransactionRestoresValuesAndAddsNothing() { /* 4 と同じ手順で Commit の代わりに Cancel */ }

    // 6. まとめたコマンドは逆の順で戻る
    [Fact]
    public void CompositeCommandUndoesInReverseOrder() { /* 記録用のコマンド 3 つ → Undo の順が 3、2、1 */ }

    // 7. Undo の結果もランタイムへ送る
    [Fact]
    public void UndoSendsTheRestoredValue()
    {
        var channel = new FakeRuntimeChannel(connected: true);   // FR-EDT-05 の送信先の偽物
        var (document, cube) = TestScenes.OneEntity();
        using var builder = new EditCommandBuilder(document, channel);  // FR-EDT-03。SceneDocument.Changed を受けて送る
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(1, 0, 0))));
        stack.Undo();
        Assert.Equal(Vec3(0, 0, 0), channel.LastSent<SetFields>().Field<Vec3>("localPosition"));
    }

    // 8. トランザクションが開いている間の Undo / Redo は何もしない
    [Fact]
    public void UndoDuringAnOpenTransactionIsIgnored() { /* 1 つ積む → BeginTransaction → Undo → 値も UndoCount も変わらない */ }
}

// 9. Tests/Editor.Tests/Undo/UndoCommandsTests.cs
[Fact]
public void UndoCommandCommitsPendingInputBeforeUndoing()
{
    var log = new List<string>();
    var stack = new UndoStack();
    stack.Execute(new RecordingCommand(log, "edit"));
    var commands = new UndoCommands(stack, new FakeCommitter(() => log.Add("commit")));
    commands.UndoCommand.Execute(null);
    Assert.Equal(["do edit", "commit", "undo edit"], log);
}
```

- 3（`SetFieldsCommand`）は 1 のテストで確かめる。コマンドを足した要件（リネーム、複製、削除、親子の変更など）は、その要件で同じ形の往復のテストを書く。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. コマンド単位の Undo / Redo の往復 | `UndoStackTests`、`UndoCommandsTests`。後の要件のコマンドは、それぞれの要件のテスト | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 値の型（`JsonNode`。FR-ECS-06 の `ComponentData`）の前の値を、参照ではなく複製で持つこと（後の変更で Undo の値が変わらないこと）。
- 上限を置かないで、編集を続けたときのメモリの増え方。問題になったら測った値を添えて報告する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. テキストの入力中の Ctrl+Z: `TextBox` の取り消しを切り（`IsUndoEnabled="False"`）、Undo では入力を確定してからエディタの Undo を呼ぶ（FR-SV-01 の「確定してから Undo される」と同じ順）。キーをつなぐのは FR-EDT-07。
2. ドラッグ中（トランザクションが開いている間）の Undo / Redo は受け付けない（何もしない）。
3. Undo の履歴の上限は置かない。メモリが問題になったら測って決める。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 変更の通知は FR-ECS-06 の `SceneDocument.Changed`、送信は FR-EDT-03 の `EditCommandBuilder` と FR-EDT-05 の `IRuntimeChannel` を使う。送信先の偽物は `FakeRuntimeChannel`（`FakeChangeSink` は作らない）。
