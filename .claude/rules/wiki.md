---
paths:
  - "work/**"
  - "Tools/Docs/**"
---

# docs を wiki として使う

- **最初に [work/index.md](../../work/index.md) を読む。** そこから、必要なファイルだけを開く。docs 全体を読まない。
- **`1次情報/草案/` は変更しない。`1次情報/` のほかのファイルは追記だけ**（D-DOC-04）。どちらも、リンク先（`](...)` の中）だけの書き換えは認める（D-DOC-132）。新しい決定は `1次情報/決定記録.md` に足す。詳しくは [documents.md](documents.md)。
- **`index.md` は生成物。** 要件ごとの作業の計画は載せない（まとまりのファイルの表から辿る。D-DOC-129）。手で書き換えない。更新は `pwsh -NoProfile -File Tools/Docs/Update-DocsIndex.ps1`。
- **`log.md` は作らない。** 変更の履歴は git log から読む: `pwsh -NoProfile -File Tools/Docs/Get-DocsLog.ps1`（`-Count`、`-Path`、`-Since`、`-Grep`、`-Files`、`-Body`）。
- **実装計画の進み具合と次の要件は、ファイルを読まずにスクリプトで出す:** `pwsh -NoProfile -File Tools/Docs/Get-PlanStatus.ps1`。`-All` を付けると、着手済みと保留の一覧も出す。
- **実装計画の状態の欄は、まとまりのファイルを読まずに、スクリプトで書き換える:** `pwsh -NoProfile -File Tools/Docs/Set-PlanStatus.ps1 -Id <要件 ID> -Status <状態> [-Note <補足に足す文>] [-Root <worktree>]`。補足に足す文を渡すと、補足の終わりに 1 文を足す。要件が 1 行に決まったときだけ、書き換える。書き換えたあと、`Tools/Docs/Sync-PlanFolders.ps1` が、全行が済んだまとまりを `実装計画/完了/` に移す。済んでいないものは、`実装計画/未完了/` に移す。そして、リンクを直す。移したものと直したものと生成物だけを、work にコミットする。`-DryRun` で、下見をする。`-NoCommit` では、コミットしない（D-DOC-131）。動きは `Tests/Check-SyncPlanFolders.ps1` が一時フォルダの work で確かめる（`RunTests.bat` の L1）。
- **作業の計画の「確認したいこと」は、スクリプトで一覧にする:** `pwsh -NoProfile -File Tools/Docs/Get-PlanQuestions.ps1`。`-Group 02` で、まとまりを絞る。`-Summary` で、件数だけを出す。
- **先に要るものがそろった「未着手」の要件は、スクリプトで出す:** `pwsh -NoProfile -File Tools/Docs/Get-PlanReady.ps1 -Root <worktree> [-Group <番号>] [-Exclude <ID>,...]`（D-PH-34）。「先に要るもの」の節が無い作業の計画は、本文で表の前にある ID を先に要るものとみなす。`work/未確定事項/` に残る項目の ID（`P-`）を、仕様書の要件の行、実装計画の表の行、作業の計画のどれかで引く要件は、一覧に出さない。その要件は、末尾に「未確定で飛ばす: <まとまり> <ID> <機能名> <P-ID>,...」で別に出す（D-PH-78）。
- **同じソースファイルを変える未着手の要件（作業の単位。D-PH-56）は、スクリプトで出す:** `pwsh -NoProfile -File Tools/Docs/Get-PlanFileOverlap.ps1 [-Group <番号>] [-Id <要件 ID>] [-AllStates] [-IncludeRegistration] [-Markdown <出力先>]`。作業の計画の「作るファイルとクラス」の表のファイルの列を、略記を展開してフルパスで突き合わせる。登録のファイル（`main.cpp` など）は、既定で数えない。まとまりをまたぐものには、印を付ける。実装計画の作るファイルを変えたら、実行する。そして、まとまりの「作業の単位」の節と合っているかを確かめる。
- **作る順番の整合性は、スクリプトで調べる:** `pwsh -NoProfile -File Tools/Docs/Test-PlanOrder.ps1`。調べるのは、次のとおり。作業の計画の「先に要るもの」の要件が、表で前にあるか（D-PH-14）。ただし、互いに依存する組の D-PH-16 と、前で最小の形を作る D-PH-17 と断った行は除く。表と作業の計画のファイルが、1 対 1 か。検証済みと承認済みの要件は、作業の計画が無くてよい（D-DOC-129）。実装計画の順番や「先に要るもの」を変えたら実行する。
- **ビジュアルテストの組（Off・On・調整）を Obsidian で横に並べて見る:** `pwsh -NoProfile -File Tools/Docs/Update-VisualReview.ps1 [-Root <worktree>]`。`Tests/Images/Visual` の組を、`work/reviews/visual/`（生成物。Git に入れない）に写す。`work/reviews/ビジュアルテストの承認.md` には、組を機能、項目の順で、VRT と応答の検査の判定と並べる。承認は、組ごと。承認は、`Tests/Images/Visual/manifest.json` の `approved`。応答の検査が FAIL の組には、承認できない印が付く。
- **タスク（`work/タスク/`）は、スクリプトで足す:** `pwsh -NoProfile -File Tools/Docs/New-Task.ps1 -Title <タスク名> [-Source] [-Branch] [-Requires] [-Ids] [-Note] [-NoCommit]`。タスクは、`タスク/未着手/` に書く。同じ名前の済んでいないタスクがあれば、足さない。書いたら、work にコミットする。済みにして `タスク/完了/` に移すのは、`Tools/Docs/Complete-MergedTasks.ps1`。このスクリプトは、`main` へのマージで、`.githooks/post-merge` と `post-commit` が呼ぶ。手で呼ぶときは、`-Branch <ブランチ> -Commit <コミット>` を渡す。
- **文書を STE（Simplified Technical English）の考え方で書き直す前と後に、文の形を数える:** `pwsh -NoProfile -File Tools/Docs/Measure-SteText.ps1 -Path "<カンマ区切りの相対パス>" [-Root <worktree>] [-Files] [-List Long|Paren|DoubleNeg|Vague] [-Top N] [-MaxLength 60]`。読み取りだけ。文の数、60 字を超える文、15 字以上の括弧、二重否定、あいまい語を数える。`-List` は、当てはまる文を「ファイル:行」で出す。`-SelfTest` で、自己検査をする。
- **書き直しの前と後で、内容が変わっていないことを確かめる:** `pwsh -NoProfile -File Tools/Docs/Test-SteInvariants.ps1 -Before <バックアップのフォルダ> -After <worktree> [-Path "<カンマ区切りの相対パス>"]`。読み取りだけ。front matter、見出しの行、コードブロック、インラインコード、リンク先を比べる。英数字の語（ID を含む）と、表の行ごとの `|` の数も比べる。日本語の字数の比が 0.85〜1.30 の外なら、NG にする。後のファイルが無いか空なら、NG にする。NG があれば、終了コード 1。`-SelfTest` で、自己検査をする。
- **docs を変えたら、コミットの前に、次の 2 つを実行する。**
  1. `pwsh -NoProfile -File Tools/Docs/Update-DocsIndex.ps1`
  2. `pwsh -NoProfile -File Tools/Docs/Test-Docs.ps1`。リンク切れ、`index.md` が最新か、仕様書の要件 ID の重複、仕様書と未確定事項の対応を調べる。エラーがあれば、直す。
- **上の 2 つは pre-commit フックが代行する**（`.githooks/pre-commit`）。clone してから 1 回だけ、`git config core.hooksPath .githooks` を設定する。worktree は設定を共有するので、1 回でよい。コミットに docs を含むと、フックは、2 つのほかに `Test-PlanOrder.ps1` も実行する。エラーがあれば、フックがコミットを止める。
- **`Test-Docs.ps1` が検査すること**: エラーは直す。警告は、内容を見て、直すか判断する。
  - エラー: リンク切れ（`1次情報/` の中も見る）、`1次情報/草案/` の変更、`1次情報/` の行の削除。`1次情報/` の行の削除がエラーなのは、追記だけのため。`1次情報/草案/` の変更と `1次情報/` の行の削除は、どちらも、リンク先だけを変えた行は認める。D- の ID の重複（草案 03 と決定記録）、`\` のリンク、生成物（`index.md`、`要件一覧.md`）が古い、要件 ID の重複もエラー。BOM、未完成の印（TODO、TBD、FIXME）、優先度の食い違いもエラー。優先度は、`仕様書/任意/` 以外は「必須」、`任意/` は「任意」。
  - 警告: 仕様書の冒頭の表の欠け、実装計画に無い要件、実装計画のファイル名の形と README の一覧からの漏れ。機能名が無い要件・重複、未確定事項と仕様書の対応も警告。存在しない ID の引用（FR-、D-、Q-、R-、S-、未確定の項目）、CRLF、400 行超、ファイル番号の重複も警告。
- **docs を一括で書き換えるスクリプトを書くときの手順**: 未コミットのファイルは、git から戻せない。
  1. 書き換えずに件数だけを出す「下見」を、先に実行する。そして、件数を確かめる。
  2. 書き込む前に、docs 全体のバックアップを取る。
  3. 本文が空や null でないことを確かめてから書く。例外が出たら止める（`$ErrorActionPreference = 'Stop'`）。例外のあとに書き続けると、空のファイルを書く。
  4. 書いたあとに、サイズ 0 のファイルが無いこと（`find work -type f -size 0`）と、`Test-Docs.ps1` を確かめる。
  5. 大きな変更の前に、コミットするかを利用者に聞く（コミットは、頼まれたときだけ行う）。
- **コミットメッセージが、docs の履歴になる。** 1 行目に「何を変えたか」、本文に「なぜ」と「影響する ID（FR-、D-、Q- など）」を書く。履歴は、後から `Get-DocsLog.ps1` で読む。そのため、「docs を更新」のような中身の無い書き方をしない。
- **機械的にできる作業は、LLM が文章でやらず、スクリプトで行う**（一覧、件数、リンク、ID の重複、表の集計、履歴の取得）。新しく機械的な作業が出たら、`Tools/Docs/` にスクリプトを足す。そして、この文書に 1 行足す。
- 文書の役割（1次情報、草案、仕様書、未確定事項、notes）は [documents.md](documents.md)。
