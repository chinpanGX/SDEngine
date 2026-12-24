---
paths:
  - "Tools/**"
  - "Tests/RunTests.bat"
  - "Tests/*.ps1"
  - "Tests/Images/**"
  - "Tests/Scenes/visual/**"
  - "Samples/Demo/Assets/VisualTests/**"
  - "Tests/VisualCapture/**"
  - "Tests/tolerances.json"
  - ".github/**"
---

# テストの道具の詳細

[build-and-test.md](build-and-test.md) から分けた詳細。実装と直しで毎回使うコマンドは、build-and-test.md にある。

## RunTests.bat の L2 と引数

- L2 は、設定違いを比べるテストと、UI 自動化を実行する。設定違いを比べるテストは、Runtime.exe のヘッドレスの描画で、同じシーンの設定違いを比べる（golden なし）。golden と比べる画像テストは、ビジュアルテストだけ。ビジュアルテストは、`Test-Images.ps1` で実行する（D-TST-40）。2 つ目の引数 `Tests\RunTests.bat Debug "<フィルタ>"` で、L2 UI automation を `dotnet test --filter` で絞れる（例: `FullyQualifiedName~Layout`）。`none` なら、UI 自動化を動かさない。このときは、SKIP と表示する（D-PH-33）。3 つ目の引数 `noimages`（`Run-Tests.ps1` では `-NoImages`）で、L2 の設定違いの比べを SKIP にする（D-PH-51）。

## x64 に戻すとき

- x64 を使うことに戻したとき（利用者が決める）の手順: x64 は、Arm64 の開発機でクロスコンパイルする。x64 は、エミュレーションで動かす。C++ は、`vcvarsarm64_amd64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=x64`。C# は `dotnet build <.csproj> -p:Platform=x64`。出力は、`Build/x64/` に分かれる。`Build/x64/` には、`bin`、`lib`、`obj`、`tests`、`uitests`、結果とログが入る。x64 の出力は、Arm64 の出力（`Build/` の直下）を上書きしない。フォルダの名前は `Directory.Build.props` の `SDBuildDir` と、`Tools/`、`Tests/` のスクリプトの「x64 なら `Build\x64`」の行で決まる。コマンドは、`Tools/sd.ps1 build|test|runtime ... -Platform x64`、`Tests\RunTests.bat <構成> "<フィルタ>" "<noimages か空>" x64`、`Tools/Run-Tests.ps1 -Platform x64`、`Tools/Test-Images.ps1 -Platform x64`、`Tools/New-EditorPackage.ps1 -Platform x64`。`Tools/Test-Images.ps1 -Platform x64` は、`-RefreshCandidates` とは組めない。候補は、Arm64 だけから作るため。`Tools/New-EditorPackage.ps1 -Platform x64` は、`Build/dist/SDEngine-Editor-<コミットの短いハッシュ>-x64/` と zip を作る。x64 でないネイティブの exe と dll があれば、一式を作らない。このときは、終了コード 1。定期テストは、x64 をビルドもテストもしない（D-ENV-18）。開発機で x64 の GPU のテストを動かすと、PC が異常停止するため。x64 は、手で実行するときだけ使う。

## 画像テスト、ヒープ確保、スクリプト、配る一式

- 画像テスト（ビジュアルテスト。`Tests/Images/Visual/`）だけを実行する: `pwsh -NoProfile -File Tools/Test-Images.ps1 [-WorkTree <worktree>] [-Filter <「機能/項目」の正規表現>] [-RefreshCandidates]`（D-PH-69、D-TST-40）。このスクリプトは、エンジンをビルドしない。先に、`Runtime`、`VisualCapture`、`Editor.Cli` をビルドする。プロジェクトのスクリプトだけは、初めに `Tools/Build-Scripts.ps1` でビルドする。結果は `Build/image-results.txt`（PASS、FAIL、CHANGED、NEW、STALE、SKIP）、ログは `Build/image-log.txt`。FAIL があれば、終了コード 1。FAIL は、承認済みの画像の差、応答の確かめの失敗、Debug Layer のメッセージ、撮影の失敗、異常終了。始められないときは、終了コード 2。始められないのは、`Runtime.exe` か `VisualCapture.exe` が無いときと、絞り込みに合う Visual の項目が無いとき。合否は、平均絶対誤差と最大誤差を、`Tests/tolerances.json` の許容値と比べて決める（D-TST-27）。 `editor/` の項目は、エディタのパネルを撮る。応答の検査はしない。結果の行は `vrt` だけを出す。
- ビジュアルテストのシーンは `Samples/Demo/Assets/VisualTests/<機能>/` に、資材は `Samples/Demo/Assets/VisualTests/Data/` にある（D-TST-46）。エディタの Project から開ける。`mtoon/` のシーンは、生成した VRM を指す。先に `Tools/Make-VisualMtoonVariants.ps1` を動かす。動かさないと、参照が `Missing` になる。見るだけのときは、シーンを保存しない。保存するとファイルが変わり、golden と合わなくなるため。
- 毎フレームのヒープ確保だけを確かめる: `pwsh -NoProfile -File Tools/Test-HeapAllocations.ps1 [-WorkTree <worktree>] [-Filter <「機能/項目」の正規表現>] [-Configuration Release|Debug]`（D-TST-41）。このスクリプトは、エンジンをビルドしない。先に、`Runtime` と `Editor.Cli` をビルドする。プロジェクトのスクリプトだけは、初めに `Tools/Build-Scripts.ps1` でビルドする。ビジュアルテストの項目（`Tests/Scenes/visual/`）のシーンを、1 つずつ `Runtime.exe --scene <.scene> --count-allocations` で実行する。絞り込みは、`Test-Images.ps1` と同じ。初めの 60 フレームを捨てたあとの、600 フレームの確保を数える。結果は `Build/heap-results.txt`（PASS、FAIL、INFO、SKIP）、ログ（FAIL の `Runtime.exe` の出力）は `Build/heap-log.txt`。既定は Release。Release では、確保が 0 でないか、数が出なければ FAIL。Debug では、MSVC の Debug の STL が、検査用のブロックを確保する。そのため、Debug では、数を INFO で出すだけで、判定しない。テストデータが無い項目と、パストレーシングの参照画像の項目は SKIP。終了コードは、FAIL が無ければ 0、FAIL があれば 1、始められないときは 2。始められないのは、`Runtime.exe` が無いときと、絞り込みに合う項目が無いとき。 `editor/` の項目は対象にしない。
- プロジェクトのスクリプト（`Samples/Demo/Assets/` の下の C++。Time Of Day など）をビルドする: `pwsh -NoProfile -File Tools/Build-Scripts.ps1 [-WorkTree <worktree>] [-Configuration Debug|Release]`。同じ構成の `Editor.Cli.exe script build` を呼ぶ。先に、`Runtime` と `Editor.Cli` をビルドする。出力は `Samples/Demo/Library/ScriptAssemblies/`（DLL と、スクリプトの型の `schema.json`）。`Runtime.exe` は、起動のときにこの DLL を読む。DLL が無いと、Time Of Day が動かない。`Library/ScriptAssemblies/` は Debug と Release で 1 つ。そのため、`RunTests.bat`（L0）、`Test-Images.ps1`、`Test-HeapAllocations.ps1` は、動かす構成で毎回ビルドし直す。`Runtime.exe` を手で動かすときは、先にこのスクリプトを実行する。終了コードは、成功が 0、ビルドエラーが 1、`Editor.Cli.exe` が無いときが 2。x64 のスクリプトは、ビルドしない。
- 配るエディタの一式を作る: `pwsh -NoProfile -File Tools/New-EditorPackage.ps1 [-WorkTree <worktree>] [-OutDir <フォルダ>] [-NoBuild] [-NoSmoke]`（D-EDT-49）。Release、Arm64 でビルドする。そして、`Build/dist/SDEngine-Editor-<コミットの短いハッシュ>/` と、同じ名前の zip を作る。アセット、ProtocolGen、`.exp`、`SDEngine.lib` でない `.lib` は入れない。スクリプトのビルドに使う `SDEngine.lib` と、エンジンのヘッダ（`Runtime/` の下の `.h` を、構成のまま `include/` に）は入れる（D-EDT-57）。AI のエージェントが使う `Editor.Cli.exe` と `Editor.Mcp.exe`、その 2 つが読む dll（`ModelContextProtocol` など）も入れる（D-EDT-59）。`Editor.exe` はこの 2 つを参照しないので、`Editor.Mcp.csproj` も別にビルドする。プロジェクトを作り、選んで開く `Hub.exe` も入れる。`Editor.exe` は Hub も参照しないので、`Hub.csproj` も別にビルドする。`Hub.exe` が無ければ、一式を作らない。このときは、終了コード 1。一式のエディタは、一式の中のヘッダと `SDEngine.lib` でスクリプトをビルドする。ARM64 でないネイティブの exe と dll があれば、一式を作らない。このときは、終了コード 1。一式のフォルダから `Runtime.exe --print-environment`、`Editor.exe --project <Assets/ のある一時フォルダ>` のメインウィンドウ、`Editor.Cli.exe help --json` の JSON、`Editor.Mcp.exe --project <Assets/ のある一時フォルダ>` の `initialize` の応答を確かめる。`Hub.exe` の窓と、引数なしの `Editor.exe` から `Hub.exe` が起動することも確かめる。外へは上げない。自己検査は `Tests/Check-EditorPackage.ps1`（`RunTests.bat` の L1）。

## 定期テストとまとまりの終わり（D-PH-76、D-PH-77、D-TST-40）

- 定期テストは、平日 11:00 に実行する。`main` へのマージは止めない。`Tools/Run-ScheduledTests.ps1` が、専用の worktree `C:\Work\SDEngine-scheduled` で `main` の HEAD に対して実行する。`RunTests.bat Debug "" noimages`（`Run-Tests.ps1 -NoImages`）で、UI 自動化は絞り込みなしで全部。画像テストは、`Test-Images.ps1` を絞り込みなしで実行する。画像テストは、FAIL が 0 であること。FAIL は、`work/タスク/未着手/` にタスクのファイルを足す（`New-Task.ps1`。work にコミットする）。FAIL は、進める役が直す。CHANGED、NEW、STALE は、`-RefreshCandidates` で候補を今の描画にする。その候補を、`scheduled-tests` にコミットする。そのブランチを origin に push し、`main` への PR（開いた PR があれば使う）を `gh pr merge --merge` でマージする。マージできなければ、PR を開いたまま残し、次の回にやり直す。ローカルの `main` は変えない。`main` にマージしたあとに、進める役が、その候補を一覧にして利用者に渡す（D-PH-69、D-TST-26）。Release も同じ範囲を実行する: `RunTests.bat Release "" noimages`（`Run-Tests.ps1 -Configuration Release -NoImages`）と、候補を更新しない `Test-Images.ps1 -Configuration Release`（D-PH-77）。`RunTests` の結果とログは、構成ごとに `Build/test-results-<構成>.txt` と `Build/test-log-<構成>.txt` に写す。あとの構成が、`Build/test-results.txt` と `Build/test-log.txt` を上書きするため。デモのスクリプトのテストは、Debug の `RunTests` の直後に、Debug の `Editor.Cli.exe test edit` と `test play` が実行する。失敗したテスト、ビルドエラー、0 でない終了コード、読めない結果は、`[FAIL] script-tests:` の行にする。FAIL は、タスクにする（FR-TST-13）。毎フレームのヒープ確保は、`Test-HeapAllocations.ps1 -Configuration Release` が、ビジュアルテストの項目のシーンで数える。0 でなければ FAIL にする。FAIL は、タスクにする（D-TST-41）。Async Compute の性能は、`Test-AsyncComputePerformance.ps1 -Configuration Release` が判定する。off と on を交互に 5 回ずつ測り、中央値どうしの比（on / off）が 1.00 以下で、on の重なりの中央値が 0 us より大きいこと。FAIL は、タスクにする。基準の GPU でなければ SKIP（FR-RG-15）。Debug と Release の `RunTests` が通ったら、配るエディタの一式を作る（`New-EditorPackage.ps1 -NoBuild`）。一式は、Release のビルドの出力から、main の `Build/dist` に作る。失敗は、タスクにする（D-EDT-49）。x64 は、ビルドもテストもしない。x64 の一式も作らない（D-ENV-18）

まとまりの終わりは、`Tools/Finish-Group.ps1 -WorkTree <worktree>` が、残ったレビューの確かめと、PR での `main` へのマージだけを行う。PR でのマージは、push、PR の作成、`gh pr merge --merge`、ローカルの `main` の fast-forward、マージしたブランチの削除の順（D-PH-83、D-PH-95）。残ったレビューがあれば、push もマージもしない。ローカルの `main` にだけコミットがあれば、止める（D-PH-85）。手順と終了コードは、`/run-plan` の §3 にある。

全体のテストと候補のコミット、その PR のマージは、`Tools/Run-ScheduledTests.ps1` が平日 11:00 に行う（D-PH-76）。全体のテストは、Debug、Release、デモのスクリプトのテスト、画像テスト、毎フレームのヒープ確保。起動するのは、GitHub Actions のワークフロー `.github/workflows/scheduled-tests.yml`（self-hosted runner `sdengine-gpu`）。`-Register` は登録せず、ワークフローに移ったことを出して終了コード 2 で終わる。古いタスク スケジューラのタスクを外すのは `-Unregister`。`-Force` を付けると、`main` が前の実行から進んでいなくても実行する。結果は `Build/scheduled-results.txt`。

定期テストを動かす self-hosted runner は、`pwsh -NoProfile -File Tools/Install-TestRunner.ps1` で入れる（FR-TST-08）。runner は `C:\actions-runner\sdengine` に入り、ラベル `sdengine-gpu` で登録される。Windows のサービスにはしない。スタートアップのフォルダの `SDEngine test runner.cmd` が、ログオンしたときに `run.cmd` を対話のプロセスとして起動する。版は、入れるときの最新の Arm64 版。登録は、利用者が `!` で実行する。Claude Code からは実行しない。`-Check` を付けると、次の 4 つを `OK:` か `FAIL:` の 1 行ずつで出す。runner が online、ラベルに `sdengine-gpu`、fork の PR の承認の設定が `all_external_contributors`、タスク スケジューラに `SDEngine scheduled tests` が無い。FAIL があれば、終了コード 1。`-Check` の判定は、`Tests/Check-TestRunner.ps1`（`RunTests.bat` の L1）が偽の `gh` と `schtasks` で確かめる。
