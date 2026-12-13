# ビルドとテスト

- まとめて実行: `Tests\RunTests.bat [Debug|Release]`。サブエージェントは `pwsh -NoProfile -File C:\Work\SDEngine\Tools\Run-Tests.ps1 -WorkTree <worktree> [-Configuration Release] [-Filter <UI の絞り込み|none>]` で起こして待つ（D-PH-42。シェルのコマンドは `timeout` を長くしても約 3 分で裏に回されるため。`RUNNING` なら同じコマンドをくり返す。固定の sleep で待たない）。L0（ビルド）と L1（単体テスト）を実行する。L2 は、Runtime.exe のヘッドレスの描画で同じシーンの設定違いを比べるテスト（golden なし）と、UI 自動化を実行する。golden と比べる画像テストはビジュアルテストだけで、`Test-Images.ps1` で回す（D-TST-40）。2 つ目の引数 `Tests\RunTests.bat Debug "<フィルタ>"` で、L2 UI automation を `dotnet test --filter` で絞れる（例: `FullyQualifiedName~Layout`）。`none` なら UI 自動化を動かさず SKIP と表示する（D-PH-33）。3 つ目の引数 `noimages`（`Run-Tests.ps1` では `-NoImages`）で、L2 の設定違いの比べを SKIP にする（D-PH-51）。
- 結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。C++ のビルドの時間も結果の行に出る（D-ENG-36。`Build/` を消していなければ差分ビルドの時間）。
- C++ のビルドのログに自分のコードの警告（`warning C`、`warning LNK`）が 1 つでもあれば、L0 を FAIL にする（D-ENG-44）。差分ビルドでは、そのときコンパイルしたファイルだけを見る。
- まとまりの完了は、残ったレビューが無いことで決め、`main` にマージする（要件ごとの完了は、受け入れ条件のテストの結果。D-PH-50）。全体の `RunTests.bat` の結果は、定期テストの結果で出す（D-PH-76）。実行していないものは「未検証」と書く。
- ビルドの対象は Arm64 と x64（D-ENV-17）。ただし今は、x64 をどこでもビルドもテストもしない（D-ENV-19。開発機で x64 の GPU のテストを動かすと PC が落ちるため）。x64 の構成は消さずに残す。既定は Arm64 で、開発と要件ごとの動作検証は Arm64 で行う。C++ は `vcvarsarm64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=ARM64`。C# は `dotnet build <.csproj>`。`dotnet build` は `.vcxproj` をビルドできない。
- x64 を使うことに戻したとき（利用者が決める）の手順: x64 は、Arm64 の開発機でクロスコンパイルし、エミュレーションで動かす。C++ は `vcvarsarm64_amd64.bat` を呼んでから `msbuild <.vcxproj> -p:Platform=x64`、C# は `dotnet build <.csproj> -p:Platform=x64`。出力は `Build/x64/`（`bin`、`lib`、`obj`、`tests`、`uitests`、結果とログ）に分かれ、Arm64 の出力（`Build/` の直下）を上書きしない。フォルダの名前は `Directory.Build.props` の `SDBuildDir` と、`Tools/`、`Tests/` のスクリプトの「x64 なら `Build\x64`」の行で決まる。コマンドは、`Tools/sd.ps1 build|test|runtime ... -Platform x64`、`Tests\RunTests.bat <構成> "<フィルタ>" "<noimages か空>" x64`、`Tools/Run-Tests.ps1 -Platform x64`、`Tools/Test-Images.ps1 -Platform x64`（候補は Arm64 だけから作るので、`-RefreshCandidates` とは組めない）、`Tools/New-EditorPackage.ps1 -Platform x64`（`Build/dist/SDEngine-Editor-<コミットの短いハッシュ>-x64/` と zip。x64 でないネイティブの exe と dll があれば作らずに終了コード 1）。定期テストは、x64 をビルドもテストもしない（D-ENV-18。開発機で x64 の GPU のテストを動かすと PC が落ちるため）。x64 は手で回すときだけ使う。
- 検証の失敗を、テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で解決しない（`.claude/rules/development-rules.md` §2.2）。

- 画像テスト（ビジュアルテスト。`Tests/Images/Visual/`）だけを回す: `pwsh -NoProfile -File Tools/Test-Images.ps1 [-WorkTree <worktree>] [-Filter <「機能/項目」の正規表現>] [-RefreshCandidates]`（D-PH-69、D-TST-40）。ビルドはしない（先に `Runtime` と `VisualCapture` をビルドする）。結果は `Build/image-results.txt`（PASS、FAIL、CHANGED、NEW、STALE、SKIP）、ログは `Build/image-log.txt`。FAIL（承認済みの画像の差、応答の確かめの失敗、Debug Layer のメッセージ、撮影の失敗、異常終了）があれば終了コード 1。始められないとき（`Runtime.exe` か `VisualCapture.exe` が無い、絞り込みに合う Visual の項目が無い）は終了コード 2。合否は平均絶対誤差と最大誤差を `Tests/tolerances.json` の許容値と比べる（D-TST-27）。
- 毎フレームのヒープ確保だけを確かめる: `pwsh -NoProfile -File Tools/Test-HeapAllocations.ps1 [-WorkTree <worktree>] [-Filter <「機能/項目」の正規表現>] [-Configuration Release|Debug]`（D-TST-41）。ビルドはしない（先に `Runtime` をビルドする）。ビジュアルテストの項目（`Tests/Scenes/visual/`。絞り込みは `Test-Images.ps1` と同じ）のシーンを 1 つずつ `Runtime.exe --scene <.scene> --count-allocations` で回し、初めの 60 フレームを捨てたあとの 600 フレームの確保を数える。結果は `Build/heap-results.txt`（PASS、FAIL、INFO、SKIP）、ログ（FAIL の `Runtime.exe` の出力）は `Build/heap-log.txt`。既定は Release で、確保が 0 でないか、数が出なければ FAIL。Debug は MSVC の Debug の STL が検査用のブロックを確保するので、数を INFO で出すだけで判定しない。テストデータが無い項目と、パストレーシングの参照画像の項目は SKIP。終了コードは、FAIL が無ければ 0、FAIL があれば 1、始められないとき（`Runtime.exe` が無い、絞り込みに合う項目が無い）は 2。
- 配るエディタの一式を作る: `pwsh -NoProfile -File Tools/New-EditorPackage.ps1 [-WorkTree <worktree>] [-OutDir <フォルダ>] [-NoBuild] [-NoSmoke]`（D-EDT-49）。Release、Arm64 でビルドし、`Build/dist/SDEngine-Editor-<コミットの短いハッシュ>/` と同じ名前の zip を作る。アセット、ProtocolGen、`.lib`、`.exp` は入れない。ARM64 でないネイティブの exe と dll があれば作らずに終了コード 1。一式のフォルダから `Runtime.exe --print-environment` と Editor.exe のメインウィンドウを確かめる。外へは上げない。自己検査は `Tests/Check-EditorPackage.ps1`（`RunTests.bat` の L1）。

## テストの絞り方と、全体を回すとき（D-PH-32、D-PH-33、D-PH-35）

実装と直しのあいだは、関係するものだけをビルドしてテストする。実装者は全体の `RunTests.bat` を回さない（D-PH-42）。全体の `RunTests.bat` は、決まった区切りでだけ回す。

| 区切り | 回すもの |
|---|---|
| 実装と直しのあいだ | 関係するプロジェクトのビルドと、関係するテストだけ（下の絞り方） |
| 要件ごとの動作検証 | しない（D-PH-81）。実装者が、関係するプロジェクトのビルド（`sd.ps1 build -Project`）と、関係するテスト（受け入れ条件のテストを含む。doctest の `-tc`/`-ts`、xUnit の `--filter`）を Debug で通す。全体の `RunTests.bat`、UI 自動化の全部、画像テスト、Release は定期テストに任せる |
| 直したあとの検証のやり直し | 失敗した分だけ（D-PH-51）。FAIL だったテストと、直しが触ったファイルに関係するテストを絞って回す。直しが触っていない PASS は前の結果を引き継ぐ。定期テストで落ちて直したときも、全体は回し直さず、落ちた項目と直しが触ったプロジェクトだけを、落ちた構成で回す |
| 定期テスト（平日 11:00。`main` へのマージは止めない。D-PH-76、D-PH-77、D-TST-40） | `Tools/Run-ScheduledTests.ps1` が、専用の worktree `C:\Work\SDEngine-scheduled` で `main` の HEAD に対して回す。`RunTests.bat Debug "" noimages`（`Run-Tests.ps1 -NoImages`）で、UI 自動化は絞り込みなしで全部。画像テストは `Test-Images.ps1` を絞り込みなしで回し、FAIL が 0 であること。FAIL は `work/タスク/未着手/` にタスクのファイルを足し（`New-Task.ps1`。work にコミットする）、進める役が直す。CHANGED、NEW、STALE は `-RefreshCandidates` で候補を今の描画にして `scheduled-tests` にコミットし、`main` にマージしたあとに進める役が一覧にして利用者に渡す（D-PH-69、D-TST-26）。Release も同じ範囲を回す: `RunTests.bat Release "" noimages`（`Run-Tests.ps1 -Configuration Release -NoImages`）と、候補を更新しない `Test-Images.ps1 -Configuration Release`（D-PH-77）。毎フレームのヒープ確保は、`Test-HeapAllocations.ps1 -Configuration Release` が、ビジュアルテストの項目のシーンで数え、0 でなければ FAIL にしてタスクにする（D-TST-41）。Debug と Release の `RunTests` が通ったら、Release のビルドの出力から、配るエディタの一式を main の `Build/dist` に作る（`New-EditorPackage.ps1 -NoBuild`。失敗はタスクにする。D-EDT-49）。x64 はビルドもテストもせず、x64 の一式も作らない（D-ENV-18） |

まとまりの終わりは、`Tools/Finish-Group.ps1 -WorkTree <worktree>` が、残ったレビューの確かめと `main` へのマージだけを行う（残ったレビューがあればマージしない。手順と終了コードは `/run-plan` の §3）。全体のテスト（Debug、Release、画像テスト、毎フレームのヒープ確保）と候補のコミット、そのマージは、`Tools/Run-ScheduledTests.ps1` が平日 11:00 に行う（D-PH-76。タスク スケジューラへの登録は `-Register`、外すのは `-Unregister`、すぐ回すのは `-Force`。結果は `Build/scheduled-results.txt`）。

絞り方:

- ビルド: `pwsh -NoProfile -File Tools/sd.ps1 build -Project <名前>`（`.vcxproj` か `.csproj` の名前。例: `Core`、`Editor.Core`）。
- C++ の単体テスト（doctest）: ビルドしたあと `Build\tests\Debug\Runtime.Tests.exe -tc="<テストケースの名前>"`（`*` が使える）、またはスイートで `-ts="<スイートの名前>"`。
- C# の単体テスト（xUnit）: `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~<名前>"`。
- UI 自動化（FlaUI）: `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~<名前>"`、または `RunTests.bat` の 2 つ目の引数。`RunTests.bat` の引数には `|` を入れない（1 つの名前で絞る）。

UI 自動化では、本物のマウスとキーボードを使わない（利用者の入力を奪うため）。UI Automation のパターン（Invoke、Value など）か、ウィンドウへの `PostMessage` で操作する。`NoRealInputGuardTests` が見張る。

## 出力を絞る（D-PH-30）

読んだ出力は会話に残り、以降のターンで毎回入力し直されるため、要る行だけを読む。

- `RunTests.bat` の画面の出力は捨てる（`cmd /c Tests\RunTests.bat Debug > NUL 2>&1`）。結果は `Build/test-results.txt` を読む。
- `Build/test-log.txt` は全文を読まない。失敗の行と前後だけを出す（例: `rg -n -C 3 -m 20 "error|FAIL|failed|Exception" Build/test-log.txt`）。
- 大きなファイル（ログ、NuGet のパッケージの XML や生成物、長いソース）は、`rg` で探してから、要る範囲だけを読む。同じファイルの全文を読み直さない。
- `git diff` は、`--stat` で大きさを見てから、ファイルを絞って出す。
- ビルドだけを確かめるときは、`Tools/sd.ps1 build -Project <プロジェクト名>`（または全体の `-Quiet`）を使う。error と warning の行と、結果の 1 行だけを出す。

## 整形と clangd

- 変更した C++ のファイルの整形: `pwsh -NoProfile -File Tools/Format-Changed.ps1`（`-Check` で書き換えずに確かめる。整形の要るファイルがあれば終了コード 1）。
- 変更した行のコーディング規約の検査: `pwsh -NoProfile -File Tools/Test-CodeStyle.ps1`（`-Root <worktree>` で worktree を調べる。`-All` で全ファイルの全行を調べ、既存の違反も出す。違反があれば終了コード 1）。ID（`D-`、`FR-`、`NFR-`）、コメントの中の URL と作業の印（`TODO`、`shortcut:` など）、`kXxx` の形の定数、`Runtime/` でのスレッドの直接の生成、ヘッダの `#pragma once`、BOM、改行、`Tests/Check-SourceSize.ps1` の行数を見る。実装者は報告の前に実行し、違反を 0 にする（D-PH-68）。
- clangd 用の `compile_commands.json`（Git に入れない）: `pwsh -NoProfile -File Tools/Gen-CompileCommands.ps1`。`.vcxproj` を変えたら作り直す。clangd の設定は `.clangd`。警告の基準は MSVC のビルドで、clangd の警告は L0 の判定に使わない。

進め方（実装、レビューの順とセッションの分担）は [development-rules.md](development-rules.md)。
