# ビルドとテスト

- まとめて実行: `Tests\RunTests.bat [Debug|Release]`。サブエージェントは `pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-Tests.ps1 -WorkTree <worktree> [-Configuration Release] [-Filter <UI の絞り込み|none>]` で起動して待つ（D-PH-42）。これは、シェルのコマンドが、`timeout` を長くしても約 3 分でバックグラウンドの実行に切り替わるため。`RUNNING` なら、同じコマンドをくり返す。固定の sleep で待たない。L0（ビルド）と L1（単体テスト）を実行する。L2 の中身と、2 つ目と 3 つ目の引数は、[test-tools.md](test-tools.md) にある。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。C++ のビルドの時間も、結果の行に出る（D-ENG-36）。`Build/` を消していなければ、差分ビルドの時間になる。
- C++ のビルドのログに自分のコードの警告（`warning C`、`warning LNK`）が 1 つでもあれば、L0 を FAIL にする（D-ENG-44）。差分ビルドでは、そのときコンパイルしたファイルだけを見る。
- まとまりの完了は、残ったレビューが無いことで決める。完了したまとまりは、`main` にマージする。要件は、関係するテストとレビューが済み、`main` にマージしたら完了（状態は「検証済み」。D-PH-99）。全体の `RunTests.bat` の結果は、定期テストの結果で出す（D-PH-76）。実行していないものは「未検証」と書く。
- ビルドの対象は Arm64 と x64（D-ENV-17）。ただし今は、x64 をどこでもビルドもテストもしない（D-ENV-19）。開発機で x64 の GPU のテストを動かすと、PC が異常停止するため。x64 の構成は消さずに残す。既定は Arm64。開発と要件ごとの動作検証は、Arm64 で行う。C++ は `vcvarsarm64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=ARM64`。C# は `dotnet build <.csproj>`。`dotnet build` は `.vcxproj` をビルドできない。
- 次の方法で、検証の失敗を解決しない（`.claude/rules/development-rules.md` §2.2）。テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制。

- 画像テスト（`Tools/Test-Images.ps1`）、毎フレームのヒープ確保（`Tools/Test-HeapAllocations.ps1`）、配るエディタの一式（`Tools/New-EditorPackage.ps1`）、x64 に戻すときの手順、定期テストの中身は、[test-tools.md](test-tools.md) にある。test-tools.md は、`Tools/` と `Tests/` のスクリプトと、ビジュアルテストのファイルを触るときに読み込まれる。
- `Runtime.exe` を手で動かす前に、`pwsh -NoProfile -File Tools/Build-Scripts.ps1 [-WorkTree <worktree>] [-Configuration Debug|Release]` で、プロジェクトのスクリプトをビルドする。DLL が無いと、Time Of Day が動かない。

## テストの絞り方と、全体を回すとき（D-PH-32、D-PH-33、D-PH-35）

実装と直しのあいだは、関係するものだけをビルドしてテストする。実装者は、全体の `RunTests.bat` を実行しない（D-PH-42）。全体の `RunTests.bat` は、決まった区切りでだけ実行する。

| 区切り | 実行するもの |
|---|---|
| 実装と直しのあいだ | 関係するプロジェクトのビルドと、関係するテストだけ（下の絞り方） |
| 要件ごとの動作検証 | しない（D-PH-81）。実装者が、関係するプロジェクトのビルド（`sd.ps1 build -Project`）と、関係するテストを Debug で通す。関係するテストは、受け入れ条件のテストを含む。テストは、doctest の `-tc`/`-ts`、xUnit の `--filter` で絞る。全体の `RunTests.bat`、UI 自動化の全部、画像テスト、Release は、定期テストに任せる |
| 直したあとの検証のやり直し | 失敗した分だけ（D-PH-51）。FAIL だったテストと、直しが触ったファイルに関係するテストを絞って実行する。直しが触っていない PASS は、前の結果を引き継ぐ。定期テストで FAIL になって直したときも、全体は実行し直さない。このときは、FAIL になった項目と直しが触ったプロジェクトだけを、FAIL になった構成で実行する |
| 定期テスト（平日 11:00。D-PH-76、D-PH-77、D-TST-40）。`main` へのマージは止めない | `Tools/Run-ScheduledTests.ps1` が実行する。中身は [test-tools.md](test-tools.md) にある |


絞り方:

- ビルド: `pwsh -NoProfile -File Tools/sd.ps1 build -Project <名前>`（`.vcxproj` か `.csproj` の名前。例: `Core`、`Editor.Core`）。
- C++ の単体テスト（doctest）: ビルドしたあと `Build\tests\Debug\Runtime.Tests.exe -tc="<テストケースの名前>"`（`*` が使える）、またはスイートで `-ts="<スイートの名前>"`。
- C# の単体テスト（xUnit）: `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~<名前>"`。
- UI 自動化（FlaUI）: `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~<名前>"`、または `RunTests.bat` の 2 つ目の引数。`RunTests.bat` の引数には `|` を入れない（1 つの名前で絞る）。

UI 自動化では、本物のマウスとキーボードを使わない（利用者の入力を奪うため）。UI Automation のパターン（Invoke、Value など）か、ウィンドウへの `PostMessage` で操作する。`NoRealInputGuardTests` が、本物のマウスとキーボードを使っていないかを検査する。

## 出力を絞る（D-PH-30）

読んだ出力は、会話に残る。その出力は、以降のターンで毎回入力し直される。そのため、要る行だけを読む。

- `RunTests.bat` の画面の出力は捨てる（`cmd /c Tests\RunTests.bat Debug > NUL 2>&1`）。結果は `Build/test-results.txt` を読む。
- `Build/test-log.txt` は全文を読まない。失敗の行と前後だけを出す（例: `rg -n -C 3 -m 20 "error|FAIL|failed|Exception" Build/test-log.txt`）。
- 大きなファイル（ログ、NuGet のパッケージの XML や生成物、長いソース）は、`rg` で探してから、要る範囲だけを読む。同じファイルの全文を読み直さない。
- `git diff` は、`--stat` で大きさを見てから、ファイルを絞って出す。
- ビルドだけを確かめるときは、`Tools/sd.ps1 build -Project <プロジェクト名>`（または全体の `-Quiet`）を使う。error と warning の行と、結果の 1 行だけを出す。

## 整形と clangd

- 変更した C++ のファイルの整形: `pwsh -NoProfile -File Tools/Format-Changed.ps1`。`-Check` を付けると、書き換えずに確かめる。`-Check` では、整形の要るファイルがあれば終了コード 1。
- 変更した行のコーディング規約の検査: `pwsh -NoProfile -File Tools/Test-CodeStyle.ps1`。`-Root <worktree>` で、worktree を調べる。`-All` で、全ファイルの全行を調べる。`-All` では、既存の違反も出す。違反があれば、終了コード 1。見るものは、ID（`D-`、`FR-`、`NFR-`）、コメントの中の URL と作業の印（`TODO`、`shortcut:` など）、`kXxx` の形の定数。`Runtime/` でのスレッドの直接の生成、ヘッダの `#pragma once`、BOM、改行、`Tests/Check-SourceSize.ps1` の行数も見る。実装者は、報告の前に実行する。違反は 0 にする（D-PH-68）。
- clangd 用の `compile_commands.json`（Git に入れない）: `pwsh -NoProfile -File Tools/Gen-CompileCommands.ps1`。`.vcxproj` を変えたら作り直す。clangd の設定は `.clangd`。警告の基準は、MSVC のビルド。clangd の警告は、L0 の判定に使わない。

進め方は、[development-rules.md](development-rules.md) にある。development-rules.md は、実装、レビューの順とセッションの分担を扱う。
