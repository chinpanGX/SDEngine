# FR-TST-03 C# の単体テスト

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [40_検証](../../仕様書/品質/40_検証.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[40_検証](../../仕様書/品質/40_検証.md) §2、§3.1 の L1、§3.2 の Q-TST-01、§3.5 の「スキップの扱い」）、[build-and-test](../../rules/build-and-test.md)、[batch-files](../../rules/batch-files.md)、決定記録から作った。

**今の状態（2026-11-22 に読んだもの）:** `Tests/RunTests.bat` は、すでに `dotnet build` で `Tests/Editor.Tests/` をビルドし、`dotnet test --no-build` で xUnit を実行して、「L1 C# unit tests (xUnit)」の行を PASS か FAIL で `Build/test-results.txt` に書く。テストは、土台の確認用の `EditorCoreInfoTests` と `ExternalLibrariesTests` だけ。つまり、受け入れ条件の骨組みはできている。この要件では、合格、失敗、SKIP の数を結果に出し（§3.5）、03 のあとの要件で足す ViewModel とコマンドのテストが、この経路でそのまま回るようにする。

### 受け入れ条件（仕様書のまま）

1. `RunTests.bat` の結果に含まれる。

要件の本文: C# の単体テスト（ViewModel とコマンド）を `RunTests.bat` から実行する。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| テストの実行 | `Tests/RunTests.bat`（変える） | — | `dotnet test` に TRX のロガー（`--logger trx`、出力先は `--results-directory Build/TestResults/`）を付け、終わったら下の `RunTests.TrxSummary.ps1` を呼んで、その出力を `Build/test-results.txt` に足す。ファイルは ASCII だけで書く（[batch-files](../../rules/batch-files.md)） |
| テストの実行 | `Tests/RunTests.TrxSummary.ps1`（新しく作る） | — | TRX を読み、合格、失敗、SKIP の数と、SKIP のテスト名と理由（xUnit の `Skip` の文）を出す。形は下の「結果の行の形」。`RunTests.bat` の中の時刻の計算と同じ呼び方で PowerShell から実行する |
| テスト | `Tests/Editor.Tests/EditorCoreInfoTests.cs`（消す） | — | ファイルの中のコメントのとおり、機能のテストが入ったら消す土台のテスト |
| Editor.Core | `Editor/Editor.Core/EditorCoreInfo.cs`（消す） | — | 同上（「機能が入ったら消す」） |

**結果の行の形:**

```text
[PASS] L1 C# unit tests (xUnit) - passed 42, failed 0, skipped 1
[SKIP] SDEngine.Editor.Tests.Inspector.SomeTests.Some_case - <Skip の理由>
```

- SKIP があるときは、その下に `[SKIP] <テスト名> - <理由>` を 1 件ずつ出す。SKIP は PASS に数えない（§3.5）。失敗が 1 つでもあれば、行は `[FAIL]` になる。
- UI 自動化と、プロセスをまたぐ統合テスト（`Tests/Editor.UiTests/`。D-TST-09）は L2 で、この要件の対象ではない。それぞれを最初に使う要件で `RunTests.bat` に別の行として足す（[40_検証](../../仕様書/品質/40_検証.md) §3.2、§3.6）。
- `Editor.Tests` は `Editor.Core` だけを参照する（画面に依存しない。[csharp-editor](../../rules/csharp-editor.md)）。WPF のプロジェクトはテストから参照しない。テストのフォルダと名前空間は、エディタの機能ごとのフォルダ（`Inspector/`、`Project/`、`Console/`、`Debugger/` など。D-ENG-52）に合わせる。
- `RunTests.TrxSummary.ps1` は [project-structure](../../project-structure.md) の `Tests/` の一覧に無い。置き場所は D-PH-15 で決めた（下の「決めたこと」の 2）。

### 手順

1. `RunTests.bat` の C# の部分を読み、今の動き（ビルド、`dotnet test`、行の書き方）を確かめる。
2. `dotnet test` に TRX のロガーと出力先を付ける。
3. `RunTests.TrxSummary.ps1` を作り、TRX から数と SKIP の理由を読む。
4. 結果の行に数を足し、SKIP の行を出す。
5. 確かめる（下の動作検証）: ふつうに回す / わざと 1 つ失敗させる / わざと 1 つ SKIP にする。わざと変えたテストは元に戻し、コミットしない。
6. `Tests\RunTests.bat` を Debug と Release で回す。

- 土台の `EditorCoreInfoTests` と `EditorCoreInfo` は、最初に C# の機能のテストを足す要件（表の順では「型情報の書き出しと Inspector 生成」FR-EDT-02）で消す。この要件の完了の条件には入れない。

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
| 1. `RunTests.bat` の結果に含まれる | `Tests\RunTests.bat Debug` と `Release` を回し、「L1 C# unit tests (xUnit)」の行に `passed N, failed 0, skipped 0` が出る。今あるテストの名前が `Build/test-log.txt` にある | `Build/test-results.txt` の行と、`Build/test-log.txt` |
| 失敗が FAIL になる | 上の `Fails_on_purpose` を置いて回すと、行が FAIL、`failed 1`、`RunTests.bat` の終了コードが 1 | その回の `Build/test-results.txt`（記録だけ残し、テストは消す） |
| SKIP が別に数えられる（§3.5） | 上の `Skipped_on_purpose` を置いて回すと、`skipped 1` と `[SKIP] <テスト名> - <理由>` の行が出て、PASS に数えない | 同上 |

- 03 のあとの要件で足す C# のテストが同じ行に入ることは、それぞれの要件の動作検証で確かめる（この要件では確かめない）。

### 実装で確かめること

- `dotnet test` の `--results-directory` で、TRX を `Build/TestResults/` に置けるか。Git に入れない場所にする（[files-and-git](../../rules/files-and-git.md)）。
- `dotnet test` が失敗したときの終了コードと、TRX の数が食い違わないか。食い違ったら、終了コードを正にする。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 結果の行の形は `[PASS] L1 C# unit tests (xUnit) - passed 42, failed 0, skipped 0`。SKIP があるときは、その下に `[SKIP] <テスト名> - <理由>` を 1 件ずつ出す。
2. TRX を読む処理は、`Tests/` の直下の別のファイル `Tests/RunTests.TrxSummary.ps1` に置く（1 行では書けないため）。
