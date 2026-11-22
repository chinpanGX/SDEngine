# FR-TST-03 C# の単体テスト

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [40_検証](../../仕様書/品質/40_検証.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[40_検証](../../仕様書/品質/40_検証.md) §2、§3.1 の L1、§3.2 の Q-TST-01、§3.5 の「スキップの扱い」）、[build-and-test](../../rules/build-and-test.md)、[batch-files](../../rules/batch-files.md)、決定記録から作った。

**今の状態（2026-11-22 に読んだもの）:** `Tests/RunTests.bat` は、すでに `dotnet build` で `Tests/Editor.Tests/` をビルドし、`dotnet test --no-build` で xUnit を実行して、「L1 C# unit tests (xUnit)」の行を PASS か FAIL で `Build/test-results.txt` に書く。テストは、土台の確認用の `EditorCoreInfoTests` と `ExternalLibrariesTests` だけ。つまり、受け入れ条件の骨組みはできている。この要件では、03 で増える ViewModel とコマンドのテストがこの経路で回ることを確かめ、SKIP の数を結果に出す（§3.5）。

### 受け入れ条件（仕様書のまま）

1. `RunTests.bat` の結果に含まれる。

要件の本文: C# の単体テスト（ViewModel とコマンド）を `RunTests.bat` から実行する。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| テストの実行 | `Tests/RunTests.bat`（変える） | — | `dotnet test` の結果から、合格、失敗、SKIP の数を読み、「L1 C# unit tests (xUnit)」の行に足す。SKIP が 1 つでもあれば、SKIP の数と理由（xUnit の `Skip` の文）を別の行に出す。SKIP は PASS に数えない（§3.5）。ファイルは ASCII だけで書く（[batch-files](../../rules/batch-files.md)） |
| テストの実行 | 数を読む処理（置き場所は「確認したいこと」の 2） | — | `dotnet test --logger trx` の結果のファイル（TRX）を読み、数と SKIP の理由を出す。`RunTests.bat` の中の時刻の計算と同じく PowerShell を呼ぶ |
| テスト | `Tests/Editor.Tests/EditorCoreInfoTests.cs`（消す） | — | ファイルの中のコメントのとおり、機能のテストが入ったら消す土台のテスト。03 の最初の ViewModel のテストが入った時点で消す |
| Editor.Core | `Editor/Editor.Core/EditorCoreInfo.cs`（消す） | — | 同上（「機能が入ったら消す」） |

- UI 自動化（`Tests/Editor.UiTests/`）と統合テスト（L2-i）は L2 で、この要件の対象ではない。それぞれを最初に使う要件で `RunTests.bat` に別の行として足す（[40_検証](../../仕様書/品質/40_検証.md) §3.2、§3.6）。
- `Editor.Tests` は `Editor.Core` だけを参照する（画面に依存しない。[csharp-editor](../../rules/csharp-editor.md)）。WPF のプロジェクトはテストから参照しない。

### 手順

1. `RunTests.bat` の C# の部分を読み、今の動き（ビルド、`dotnet test`、行の書き方）を確かめる。
2. `dotnet test` に TRX のロガーを付け、合格、失敗、SKIP の数と SKIP の理由を読む処理を作る。
3. 結果の行に数を足し、SKIP の行を出す。
4. 確かめる（下の動作検証）: ふつうに回す / わざと 1 つ失敗させる / わざと 1 つ SKIP にする。わざと変えたテストは元に戻し、コミットしない。
5. 03 の最初の ViewModel のテストが入ったら、土台の `EditorCoreInfoTests` と `EditorCoreInfo` を消す。
6. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード

この要件のテストは、`RunTests.bat` の動きそのもの。確かめるための一時的なテスト（コミットしない）:

```csharp
// 一時的に Tests/Editor.Tests/RunTestsCheck.cs に置き、確かめたら消す
public class RunTestsCheck
{
    [Fact]
    public void Fails_on_purpose() => Assert.Fail("RunTests.bat が FAIL を出すかの確認");

    [Fact(Skip = "RunTests.bat が SKIP を数えるかの確認")]
    public void Skipped_on_purpose() { }
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `RunTests.bat` の結果に含まれる | `Tests\RunTests.bat Debug` と `Release` を回し、「L1 C# unit tests (xUnit)」の行に合格の数が出る。03 で足したテスト（Inspector、Project、Console、Rendering Debugger）の名前が `Build/test-log.txt` にある | `Build/test-results.txt` の行と、`Build/test-log.txt` |
| 失敗が FAIL になる | 上の `Fails_on_purpose` を置いて回すと、行が FAIL、`RunTests.bat` の終了コードが 1 | その回の `Build/test-results.txt`（記録だけ残し、テストは消す） |
| SKIP が別に数えられる（§3.5） | 上の `Skipped_on_purpose` を置いて回すと、SKIP の数と理由の行が出て、PASS に数えない | 同上 |

### 実装で確かめること

- `dotnet test` の TRX の出力先を `Build/` の下にできるか（`--results-directory`）。Git に入れない場所にする（[files-and-git](../../rules/files-and-git.md)）。
- `dotnet test` が失敗したときの終了コードと、TRX の数が食い違わないか。食い違ったら、終了コードを正にする。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **結果の行に数を出す形。** 案: `[PASS] L1 C# unit tests (xUnit) - passed 42, failed 0, skipped 0`。SKIP があるときは、その下に `[SKIP] <テスト名> - <理由>` を 1 件ずつ出す。
2. **TRX を読む PowerShell の処理を、`RunTests.bat` の中に書くか、別のファイルにするか。** [project-structure](../../project-structure.md) の `Tests/` には `RunTests.bat` しか無い。案: 1 行で書けないので、`Tests/RunTests.TrxSummary.ps1` のように `Tests/` の直下に別のファイルで置く。
