# FR-CON-01 Console のログ一覧

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [27_Console](../../仕様書/エディタ/27_Console.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[27_Console](../../仕様書/エディタ/27_Console.md) §2、S-06 の Console の図と注）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。受け取ったログを Console パネルが表示する部分だけを作る。ランタイムからのログの転送とステータスバーへの表示は、ログとシェーダエラーの Console 表示（FR-EDT-12）で作る（27 の「この仕様書で扱わない」）。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

要件の本文: ログの一覧、Info / Warning / Error の絞り込みと件数、Collapse、Clear、選んだログの詳細表示。スタックトレースからソースを開く機能は作らない（D-SCOPE-13）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Console/ConsoleViewModel.cs` | `SDEngine.Editor.Core.Console.ConsoleViewModel` | `Add(LogEntry)` で受け取る。`VisibleEntries`、`InfoCount` / `WarningCount` / `ErrorCount`（絞り込みによらず全体の数）、種類ごとの表示の切り替え `ShowInfo` / `ShowWarning` / `ShowError`（3 つが独立した ON / OFF。初めは 3 つとも ON。D-DBG-06）、`IsCollapsed`（種類と本文の全文が同じものを 1 行にまとめ、最初に届いた位置に置いて回数を出す）、`ClearCommand`、`SelectedEntry`、`DetailText`。ログの数に上限は置かない |
| Editor.Core | `Console/ConsoleEntryViewModel.cs` | `ConsoleEntryViewModel` | 1 行。`Level`、`TimeText`（S-06 の `12:01:03`）、`FirstLine`（一覧に出す 1 行目）、`Message`（全文）、`Count`（Collapse のときの回数） |
| Editor.Core | （FR-EDT-03、FR-EDT-12 で作る） | `LogBatch` の 1 件（`SDEngine.Editor.Core.Logging.LogEntry`。FR-EDT-12） | ログの 1 件（種類、時刻、カテゴリ、本文、任意でファイルと行）。メッセージ `LogBatch`（C §3 の一覧。[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節）は FR-EDT-03 が `Protocol/Messages.h` に足し、生成した C# の型を使う。`RuntimeEventRouter`（FR-EDT-03）がログの受け手に渡し、FR-EDT-12 がそこから Console とステータスバーに配る（FR-EDT-05 の作業の計画は、その受け手を `LogStore` と呼んでいる） |
| Editor | `Console/ConsolePanel.xaml(.cs)` | `ConsolePanel` | 上の行: Clear、Collapse、種類ごとの件数のボタン（トグル。S-06 の注の「押すとその種類だけに絞る」は、ほかの 2 つを OFF にしたときの見え方。D-DBG-06）。中: 一覧（仮想化）。下: 選んだログの詳細（全文）。パネルは C# の属性で登録する（FR-EDT-11）。既定の置き場所は下段のタブ |

- ログはエディタの UI スレッドで受け取る（通信のスレッドから Dispatcher で戻す。Q-EDT-03）。`ConsoleViewModel` は UI スレッドだけで使う。
- シェーダのコンパイルエラーも同じ形で届き、同じ一覧に出る（FR-EDT-12、S-06）。詳細には、届いた全文（行と桁と、ソースの行の抜き出しを含む）をそのまま出す。

### 手順

1. `ConsoleViewModel` のテストを先に書く（下の 1〜5）。
2. 一覧、件数、絞り込み、Collapse、Clear、詳細を実装する。
3. `ConsolePanel` を作る。FR-EDT-12 のログの受け手（`LogStore`）から `Add` を呼ぶようにつなぐ。
4. `Tests\RunTests.bat` を回す。

### テストコード（`Tests/Editor.Tests/Console/`）

```csharp
// Console/ConsoleViewModelTests.cs
public class ConsoleViewModelTests
{
    private static LogEntry Info(string text) => LogFixture.Entry(LogLevel.Info, text);
    private static LogEntry Warning(string text) => LogFixture.Entry(LogLevel.Warning, text);
    private static LogEntry Error(string text) => LogFixture.Entry(LogLevel.Error, text);

    [Fact]   // 1
    public void Entries_are_listed_in_arrival_order_with_counts_per_level()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("Agility SDK loaded: D3D12SDKVersion = 620"));
        console.Add(Warning("Brick_Normal.png: imported as sRGB, expected linear"));
        console.Add(Error("Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'"));

        Assert.Equal(3, console.VisibleEntries.Count);
        Assert.Equal((1, 1, 1), (console.InfoCount, console.WarningCount, console.ErrorCount));
    }

    [Fact]   // 2
    public void Hiding_a_level_removes_its_entries_but_keeps_the_counts()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("a"));
        console.Add(Warning("b"));
        console.Add(Error("c"));
        Assert.True(console.ShowInfo && console.ShowWarning && console.ShowError);   // 初めは 3 つとも ON

        console.ShowInfo = false;      // 3 つは独立した切り替え
        console.ShowWarning = false;

        Assert.Equal(["c"], console.VisibleEntries.Select(entry => entry.FirstLine));
        Assert.Equal((1, 1, 1), (console.InfoCount, console.WarningCount, console.ErrorCount));
    }

    [Fact]   // 3
    public void Collapse_merges_identical_messages_and_shows_the_count()
    {
        var console = new ConsoleViewModel();
        console.Add(Info("other"));
        console.Add(Warning("same"));
        console.Add(Info("same"));      // 種類が違えば別の行
        console.Add(Warning("same"));

        console.IsCollapsed = true;

        Assert.Equal([("other", 1), ("same", 2), ("same", 1)],
                     console.VisibleEntries.Select(entry => (entry.FirstLine, entry.Count)));   // 最初に届いた位置
        Assert.Equal(LogLevel.Warning, console.VisibleEntries[1].Level);
    }

    [Fact]   // 4
    public void Clear_empties_the_list_and_the_counts() { }

    [Fact]   // 5
    public void Selecting_an_entry_shows_its_full_text_in_the_detail()
    {
        var console = new ConsoleViewModel();
        console.Add(Error("Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'\n    float3 c = albedo2 * light;"));
        console.SelectedEntry = console.VisibleEntries.Single();
        Assert.Contains("float3 c = albedo2 * light;", console.DetailText);
        Assert.Equal("Lit.hlsl:42:17: error: use of undeclared identifier 'albedo2'", console.SelectedEntry.FirstLine);
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `ConsoleViewModelTests`（一覧と件数、絞り込み、Collapse、Clear、詳細） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 実際のログが出ること | FR-EDT-12 の転送のテストと合わせ、ランタイムとつないで起動ログ（Agility SDK の版）が一覧に出ることを確かめる | スクリーンショット（L3 の代わりにはしない） |

### 実装で確かめること

- ログがたくさん届いたとき（`LogBatch` は 1 回に 256 件まで。C §3 の一覧）に、一覧の追加で UI が固まらないか。固まるなら、バッチごとにまとめて追加する。
- 上限を置かないので、長く動かしたときのメモリの増え方を見る。問題になったら報告する（上限を勝手に足さない）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 種類ごとの件数のボタンは、Unity と同じ独立した ON / OFF の切り替えにし、初めは 3 つとも ON（S-06 の注の「その種類だけに絞る」は、ほかの 2 つを OFF にしたときの見え方と読む。D-DBG-06 と同じ）。件数は、絞り込みによらず全体の数を出す。
2. Collapse は、種類と本文の全文が同じものを 1 行にまとめ、最初に届いた位置に置いて回数を出す（Unity と同じ）。
3. ログの数に上限は置かずに作り、メモリが問題になったら報告する。
