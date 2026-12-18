# ビルドとテスト

- まとめて実行: `Tests\RunTests.bat [Debug|Release]`。サブエージェントは `pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-Tests.ps1 -WorkTree <worktree> [-Configuration Release] [-Filter <UI の絞り込み|none>]` で起動して待つ（D-PH-42）。これは、シェルのコマンドが、`timeout` を長くしても約 3 分でバックグラウンドの実行に切り替わるため。`RUNNING` なら、同じコマンドをくり返す。固定の sleep で待たない。L0（ビルド）と L1（単体テスト）を実行する。L2 は、設定違いを比べるテストと、UI 自動化を実行する。設定違いを比べるテストは、Runtime.exe のヘッドレスの描画で、同じシーンの設定違いを比べる（golden なし）。golden と比べる画像テストは、ビジュアルテストだけ。ビジュアルテストは、`Test-Images.ps1` で実行する（D-TST-40）。2 つ目の引数 `Tests\RunTests.bat Debug "<フィルタ>"` で、L2 UI automation を `dotnet test --filter` で絞れる（例: `FullyQualifiedName~Layout`）。`none` なら、UI 自動化を動かさない。このときは、SKIP と表示する（D-PH-33）。3 つ目の引数 `noimages`（`Run-Tests.ps1` では `-NoImages`）で、L2 の設定違いの比べを SKIP にする（D-PH-51）。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。C++ のビルドの時間も、結果の行に出る（D-ENG-36）。`Build/` を消していなければ、差分ビルドの時間になる。
- C++ のビルドのログに自分のコードの警告（`warning C`、`warning LNK`）が 1 つでもあれば、L0 を FAIL にする（D-ENG-44）。差分ビルドでは、そのときコンパイルしたファイルだけを見る。
- まとまりの完了は、残ったレビューが無いことで決める。完了したまとまりは、`main` にマージする。要件ごとの完了は、受け入れ条件のテストの結果で決める（D-PH-50）。全体の `RunTests.bat` の結果は、定期テストの結果で出す（D-PH-76）。実行していないものは「未検証」と書く。
- ビルドの対象は Arm64 と x64（D-ENV-17）。ただし今は、x64 をどこでもビルドもテストもしない（D-ENV-19）。開発機で x64 の GPU のテストを動かすと、PC が異常停止するため。x64 の構成は消さずに残す。既定は Arm64。開発と要件ごとの動作検証は、Arm64 で行う。C++ は `vcvarsarm64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=ARM64`。C# は `dotnet build <.csproj>`。`dotnet build` は `.vcxproj` をビルドできない。
- x64 を使うことに戻したとき（利用者が決める）の手順: x64 は、Arm64 の開発機でクロスコンパイルする。x64 は、エミュレーションで動かす。C++ は、`vcvarsarm64_amd64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=x64`。C# は `dotnet build <.csproj> -p:Platform=x64`。出力は、`Build/x64/` に分かれる。`Build/x64/` には、`bin`、`lib`、`obj`、`tests`、`uitests`、結果とログが入る。x64 の出力は、Arm64 の出力（`Build/` の直下）を上書きしない。フォルダの名前は `Directory.Build.props` の `SDBuildDir` と、`Tools/`、`Tests/` のスクリプトの「x64 なら `Build\x64`」の行で決まる。コマンドは、`Tools/sd.ps1 build|test|runtime ... -Platform x64`、`Tests\RunTests.bat <構成> "<フィルタ>" "<noimages か空>" x64`、`Tools/Run-Tests.ps1 -Platform x64`、`Tools/Test-Images.ps1 -Platform x64`、`Tools/New-EditorPackage.ps1 -Platform x64`。`Tools/Test-Images.ps1 -Platform x64` は、`-RefreshCandidates` とは組めない。候補は、Arm64 だけから作るため。`Tools/New-EditorPackage.ps1 -Platform x64` は、`Build/dist/SDEngine-Editor-<コミットの短いハッシュ>-x64/` と zip を作る。x64 でないネイティブの exe と dll があれば、一式を作らない。このときは、終了コード 1。定期テストは、x64 をビルドもテストもしない（D-ENV-18）。開発機で x64 の GPU のテストを動かすと、PC が異常停止するため。x64 は、手で実行するときだけ使う。
- 次の方法で、検証の失敗を解決しない（`.claude/rules/development-rules.md` §2.2）。テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制。

- 画像テスト（ビジュアルテスト。`Tests/Images/Visual/`）だけを実行する: `pwsh -NoProfile -File Tools/Test-Images.ps1 [-WorkTree <worktree>] [-Filter <「機能/項目」の正規表現>] [-RefreshCandidates]`（D-PH-69、D-TST-40）。このスクリプトは、エンジンをビルドしない。先に、`Runtime`、`VisualCapture`、`Editor.Cli` をビルドする。プロジェクトのスクリプトだけは、初めに `Tools/Build-Scripts.ps1` でビルドする。結果は `Build/image-results.txt`（PASS、FAIL、CHANGED、NEW、STALE、SKIP）、ログは `Build/image-log.txt`。FAIL があれば、終了コード 1。FAIL は、承認済みの画像の差、応答の確かめの失敗、Debug Layer のメッセージ、撮影の失敗、異常終了。始められないときは、終了コード 2。始められないのは、`Runtime.exe` か `VisualCapture.exe` が無いときと、絞り込みに合う Visual の項目が無いとき。合否は、平均絶対誤差と最大誤差を、`Tests/tolerances.json` の許容値と比べて決める（D-TST-27）。
- 毎フレームのヒープ確保だけを確かめる: `pwsh -NoProfile -File Tools/Test-HeapAllocations.ps1 [-WorkTree <worktree>] [-Filter <「機能/項目」の正規表現>] [-Configuration Release|Debug]`（D-TST-41）。このスクリプトは、エンジンをビルドしない。先に、`Runtime` と `Editor.Cli` をビルドする。プロジェクトのスクリプトだけは、初めに `Tools/Build-Scripts.ps1` でビルドする。ビジュアルテストの項目（`Tests/Scenes/visual/`）のシーンを、1 つずつ `Runtime.exe --scene <.scene> --count-allocations` で実行する。絞り込みは、`Test-Images.ps1` と同じ。初めの 60 フレームを捨てたあとの、600 フレームの確保を数える。結果は `Build/heap-results.txt`（PASS、FAIL、INFO、SKIP）、ログ（FAIL の `Runtime.exe` の出力）は `Build/heap-log.txt`。既定は Release。Release では、確保が 0 でないか、数が出なければ FAIL。Debug では、MSVC の Debug の STL が、検査用のブロックを確保する。そのため、Debug では、数を INFO で出すだけで、判定しない。テストデータが無い項目と、パストレーシングの参照画像の項目は SKIP。終了コードは、FAIL が無ければ 0、FAIL があれば 1、始められないときは 2。始められないのは、`Runtime.exe` が無いときと、絞り込みに合う項目が無いとき。
- プロジェクトのスクリプト（`Assets/` の下の C++。Time Of Day など）をビルドする: `pwsh -NoProfile -File Tools/Build-Scripts.ps1 [-WorkTree <worktree>] [-Configuration Debug|Release]`。同じ構成の `Editor.Cli.exe script build` を呼ぶ。先に、`Runtime` と `Editor.Cli` をビルドする。出力は `Library/ScriptAssemblies/`（DLL と、スクリプトの型の `schema.json`）。`Runtime.exe` は、起動のときにこの DLL を読む。DLL が無いと、Time Of Day が動かない。`Library/ScriptAssemblies/` は Debug と Release で 1 つ。そのため、`RunTests.bat`（L0）、`Test-Images.ps1`、`Test-HeapAllocations.ps1` は、動かす構成で毎回ビルドし直す。`Runtime.exe` を手で動かすときは、先にこのスクリプトを実行する。終了コードは、成功が 0、ビルドエラーが 1、`Editor.Cli.exe` が無いときが 2。x64 のスクリプトは、ビルドしない。
- 配るエディタの一式を作る: `pwsh -NoProfile -File Tools/New-EditorPackage.ps1 [-WorkTree <worktree>] [-OutDir <フォルダ>] [-NoBuild] [-NoSmoke]`（D-EDT-49）。Release、Arm64 でビルドする。そして、`Build/dist/SDEngine-Editor-<コミットの短いハッシュ>/` と、同じ名前の zip を作る。アセット、ProtocolGen、`.exp`、`SDEngine.lib` でない `.lib` は入れない。スクリプトのビルドに使う `SDEngine.lib` と、エンジンのヘッダ（`Runtime/` の下の `.h` を、構成のまま `include/` に）は入れる（D-EDT-57）。AI のエージェントが使う `Editor.Cli.exe` と `Editor.Mcp.exe`、その 2 つが読む dll（`ModelContextProtocol` など）も入れる（D-EDT-59）。`Editor.exe` はこの 2 つを参照しないので、`Editor.Mcp.csproj` も別にビルドする。一式のエディタは、一式の中のヘッダと `SDEngine.lib` でスクリプトをビルドする。ARM64 でないネイティブの exe と dll があれば、一式を作らない。このときは、終了コード 1。一式のフォルダから `Runtime.exe --print-environment`、Editor.exe のメインウィンドウ、`Editor.Cli.exe help --json` の JSON、`Editor.Mcp.exe --project <Assets/ のある一時フォルダ>` の `initialize` の応答を確かめる。外へは上げない。自己検査は `Tests/Check-EditorPackage.ps1`（`RunTests.bat` の L1）。

## テストの絞り方と、全体を回すとき（D-PH-32、D-PH-33、D-PH-35）

実装と直しのあいだは、関係するものだけをビルドしてテストする。実装者は、全体の `RunTests.bat` を実行しない（D-PH-42）。全体の `RunTests.bat` は、決まった区切りでだけ実行する。

| 区切り | 実行するもの |
|---|---|
| 実装と直しのあいだ | 関係するプロジェクトのビルドと、関係するテストだけ（下の絞り方） |
| 要件ごとの動作検証 | しない（D-PH-81）。実装者が、関係するプロジェクトのビルド（`sd.ps1 build -Project`）と、関係するテストを Debug で通す。関係するテストは、受け入れ条件のテストを含む。テストは、doctest の `-tc`/`-ts`、xUnit の `--filter` で絞る。全体の `RunTests.bat`、UI 自動化の全部、画像テスト、Release は、定期テストに任せる |
| 直したあとの検証のやり直し | 失敗した分だけ（D-PH-51）。FAIL だったテストと、直しが触ったファイルに関係するテストを絞って実行する。直しが触っていない PASS は、前の結果を引き継ぐ。定期テストで FAIL になって直したときも、全体は実行し直さない。このときは、FAIL になった項目と直しが触ったプロジェクトだけを、FAIL になった構成で実行する |
| 定期テスト（平日 11:00。D-PH-76、D-PH-77、D-TST-40）。`main` へのマージは止めない | `Tools/Run-ScheduledTests.ps1` が、専用の worktree `C:\Work\SDEngine-scheduled` で `main` の HEAD に対して実行する。`RunTests.bat Debug "" noimages`（`Run-Tests.ps1 -NoImages`）で、UI 自動化は絞り込みなしで全部。画像テストは、`Test-Images.ps1` を絞り込みなしで実行する。画像テストは、FAIL が 0 であること。FAIL は、`work/タスク/未着手/` にタスクのファイルを足す（`New-Task.ps1`。work にコミットする）。FAIL は、進める役が直す。CHANGED、NEW、STALE は、`-RefreshCandidates` で候補を今の描画にする。その候補を、`scheduled-tests` にコミットする。そのブランチを origin に push し、`main` への PR（開いた PR があれば使う）を `gh pr merge --merge` でマージする。マージできなければ、PR を開いたまま残し、次の回にやり直す。ローカルの `main` は変えない。`main` にマージしたあとに、進める役が、その候補を一覧にして利用者に渡す（D-PH-69、D-TST-26）。Release も同じ範囲を実行する: `RunTests.bat Release "" noimages`（`Run-Tests.ps1 -Configuration Release -NoImages`）と、候補を更新しない `Test-Images.ps1 -Configuration Release`（D-PH-77）。毎フレームのヒープ確保は、`Test-HeapAllocations.ps1 -Configuration Release` が、ビジュアルテストの項目のシーンで数える。0 でなければ FAIL にする。FAIL は、タスクにする（D-TST-41）。Async Compute の性能は、`Test-AsyncComputePerformance.ps1 -Configuration Release` が判定する。off と on を交互に 5 回ずつ測り、中央値どうしの比（on / off）が 1.00 以下で、on の重なりの中央値が 0 us より大きいこと。FAIL は、タスクにする。基準の GPU でなければ SKIP（FR-RG-15）。Debug と Release の `RunTests` が通ったら、配るエディタの一式を作る（`New-EditorPackage.ps1 -NoBuild`）。一式は、Release のビルドの出力から、main の `Build/dist` に作る。失敗は、タスクにする（D-EDT-49）。x64 は、ビルドもテストもしない。x64 の一式も作らない（D-ENV-18） |

まとまりの終わりは、`Tools/Finish-Group.ps1 -WorkTree <worktree>` が、残ったレビューの確かめと、PR での `main` へのマージだけを行う。PR でのマージは、push、PR の作成、`gh pr merge --merge`、ローカルの `main` の fast-forward の順（D-PH-83）。残ったレビューがあれば、push もマージもしない。ローカルの `main` にだけコミットがあれば、止める（D-PH-85）。手順と終了コードは、`/run-plan` の §3 にある。

全体のテストと候補のコミット、その PR のマージは、`Tools/Run-ScheduledTests.ps1` が平日 11:00 に行う（D-PH-76）。全体のテストは、Debug、Release、画像テスト、毎フレームのヒープ確保。起動するのは、GitHub Actions のワークフロー `.github/workflows/scheduled-tests.yml`（self-hosted runner `sdengine-gpu`）。`-Register` は登録せず、ワークフローに移ったことを出して終了コード 2 で終わる。古いタスク スケジューラのタスクを外すのは `-Unregister`。`-Force` を付けると、`main` が前の実行から進んでいなくても実行する。結果は `Build/scheduled-results.txt`。

定期テストを動かす self-hosted runner は、`pwsh -NoProfile -File Tools/Install-TestRunner.ps1` で入れる（FR-TST-08）。runner は `C:\actions-runner\sdengine` に入り、ラベル `sdengine-gpu` で登録される。Windows のサービスにはしない。スタートアップのフォルダの `SDEngine test runner.cmd` が、ログオンしたときに `run.cmd` を対話のプロセスとして起動する。版は、入れるときの最新の Arm64 版。登録は、利用者が `!` で実行する。Claude Code からは実行しない。`-Check` を付けると、次の 4 つを `OK:` か `FAIL:` の 1 行ずつで出す。runner が online、ラベルに `sdengine-gpu`、fork の PR の承認の設定が `all_external_contributors`、タスク スケジューラに `SDEngine scheduled tests` が無い。FAIL があれば、終了コード 1。`-Check` の判定は、`Tests/Check-TestRunner.ps1`（`RunTests.bat` の L1）が偽の `gh` と `schtasks` で確かめる。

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
