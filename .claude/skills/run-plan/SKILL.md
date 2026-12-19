---
name: run-plan
description: SDEngine の実装計画（work/実装計画/）を、1 つのプロンプトで最後まで進める（D-PH-09）。Claude Code は進める役をし、未承認の画像を一覧にして利用者に承認を頼む（D-TST-26）。実装と失敗の直しは Fable（下調べが「易」とした要件の実装だけ Opus）、コードレビューは Opus のサブエージェント（`.claude/agents/sd-*`）に任せる。要件ごとの動作検証はせず、テストは定期テストに任せる（D-PH-40、D-PH-67、D-PH-71、D-PH-72、D-PH-79、D-PH-81）。要件 1 件の流れは、Workflow の `sd-requirement` が決まった手順で進める（D-PH-73）。「実装計画を最後まで進めて」「/run-plan」と言われたときに使う。
argument-hint: "[開始するまとまりの番号（省略すると Get-PlanStatus の次の要件から）]"
---

# run-plan: 実装計画を最後まで進める

あなたは**進める役**（`.claude/rules/development-rules.md` §3）。自分ではコードを書かない。要件を選ぶ。要件ごとに、**Workflow の `sd-requirement`**（`.claude/workflows/sd-requirement.js`）に任せる。`sd-requirement` は、下調べ、実装、コミット、レビューを決まった手順で進める。動作検証はしない（D-PH-81）。進める役は、返ってきた 1 行を判定する。進める役は、まとまりの準備とマージをする。要件の中のやり取り（実装者の報告、レビュー）は、Workflow の中で閉じる。進める役の会話には入れない（D-PH-73）。**人の返事を待たずに、最後のまとまりまで進める**（D-PH-09）。この作業の中では、コミットとマージを毎回聞かずに行ってよい（利用者が `/run-plan` で頼んだ範囲）。push は、`main` 以外のブランチにだけ行う。`main` への push と force push はしない（D-PH-83）。

引数: `$ARGUMENTS`

## 0. 始める前に（1 回だけ）

1. `.claude/rules/development-rules.md` を読む。docs 全体は読まない。
2. `pwsh -NoProfile -File Tools/Docs/Get-PlanStatus.ps1 -All` で、次の要件と、着手済み・保留の要件を出す。
3. `work/未確定事項/` が残っていても止めない（D-PH-78）。残る項目の ID（`P-`）を引く要件は、`Get-PlanReady.ps1` が「未確定で飛ばす: <まとまり> <ID> <機能名> <P-ID>」で出す。その要件は、作らない（状態は未着手のまま）。§4 の報告に書く。
4. worktree の状態を確かめる: `pwsh -NoProfile -File Tools/Use-Worktree.ps1 -List`。見るのは、4 つの worktree のブランチ、未コミットの変更の数、main にマージ済みか。未コミットの変更（busy）があれば、その要件の続きとして、同じ要件で `sd-requirement` を起動する。Workflow は、未コミットの変更を見て、続きから始める。**worktree を新しく作らない、消さない**（D-PH-43）。無い worktree は、次の `Use-Worktree.ps1 -Slot` が作る。
5. **ビルドは Arm64 だけ（D-ENV-17、D-ENV-19）:** 今は、x64 をビルドもテストもしない。開発機で x64 の GPU のテストを動かすと、PC が異常停止するため。x64 の構成（`-p:Platform=x64`、`vcvarsarm64_amd64.bat`、`Build/x64/`）は消さない。要件ごとの動作検証は Arm64 で行う。
6. **定期テストの結果を見る（D-PH-76、D-PH-77、D-TST-40）:** 全体のテストは、平日 11:00 に、GitHub Actions のワークフロー `scheduled-tests.yml`（self-hosted runner `sdengine-gpu`）が `Tools/Run-ScheduledTests.ps1` で実行する。実行の場所は、専用の worktree `C:\Work\SDEngine-scheduled`、ブランチ `scheduled-tests`。`Build/scheduled-results.txt` の最後の行 `SCHEDULED <語>` を見る。
   - `PASS`、`SKIP`（前の回から main が変わっていない）: なにもしない。
   - `TEST_FAIL`: FAIL は、`work/タスク/未着手/` に「定期テストの FAIL を直す: ...」のファイルで足されている。そのファイルは、work にコミット済み（`New-Task.ps1`）。FAIL ごとに、関係する要件で `sd-requirement` を起動する。ただし、保留と未検証の要件の分は除く。FAIL は、`note` の「続き: 直す内容: <FAIL の行>」で渡して直す（D-PH-33）。直しでは、全体を実行し直さない。FAIL になった項目と、直しが触ったプロジェクトだけを、FAIL になった構成で絞って実行する（D-PH-51）。直しに着手したら、タスクのファイルの `状態:` を `作業中`、`ブランチ:` を直しのブランチにする。そのブランチを `main` にマージすると、フックが、状態を「済み」にする。フックは、そのタスクを `work/タスク/完了/` に移す。
   - `MAIN_BUSY`、`MERGE_CONFLICT`: 画像の候補の PR をマージできなかった（push、PR の作成、`gh pr merge` の失敗か、衝突）。PR は開いたまま残る。定期テストは、次の回にやり直す。そのため、続けて 2 回出たら報告する。
   - `BAD_START`: 出力の理由を報告する。
   - 定期テストが画像の候補の PR を `gh pr merge --merge` でマージしたあと（結果の `merged` の行）は、未承認の画像を一覧にして利用者に渡す。候補は origin の `main` にだけ入るので、先にローカルの `main` を `git pull --ff-only origin main` で合わせてから読む。渡し方は、§3 の 3 と同じ（D-TST-26）。
7. **作業の計画のレビューを確かめる（D-PH-87、D-PH-93、D-PH-94）:** 要件を実装に渡す前に、その要件について §1 の 3 を行う。途中から続けるまとまりも同じ。計画のレビューが済んでいない未着手の要件は、実装に入れない。

## 0.5 並行して進める（D-PH-34、D-PH-35、D-PH-56）

- 実装専用の worktree は `C:\Work\SDEngine-impl`、`SDEngine-impl2`、`SDEngine-impl3`、`SDEngine-impl4`（slot 1〜4）。各 worktree に同時に 1 要件まで割り当てる。worktree は使い回す。ほかの場所に、新しく作らない（D-PH-43）。
- `pwsh -NoProfile -File Tools/Docs/Get-PlanReady.ps1 -Root <worktree> [-Group <番号>] [-Exclude <他で実装中のID>]` で候補を出す。互いに依存せず、同じファイルやクラスを作らない要件を選ぶ。選んだ要件の担当に、パスとブランチを渡す。ビルドとテストは割り当て先で実行する。
- **作業の単位は分けない（D-PH-56）。** まとまりのファイルの「作業の単位」の節にある要件は、同じソースファイルを変えるもの。この要件は、1 つの worktree の 1 つのブランチに割り当てる。そして、表の順に 1 要件ずつ続けて作る。単位の一部だけを別の worktree に渡さない。同じファイルを変える要件は `pwsh -NoProfile -File Tools/Docs/Get-PlanFileOverlap.ps1 -Group <番号>` で確かめる（登録のファイルだけの重なりは単位にしない）。
- 同じまとまりを分担する場合の枝名と取り込みは development-rules §5 に従う。**終わりは Workflow の終わりの知らせ（task-notification）で受ける（D-PH-73）。** 返り値の 1 行を §2 の 2 で判定する。固定の時間ごとに、`date`、`git status`、`ListAgents` を実行して確認しない。確認のたびに、大きな文脈を読み直すため。**止まった疑いの監視は、Monitor で行う（D-PH-46）。** Workflow を動かしているあいだは、Monitor ツール（`timeout_ms: 1800000`）で `pwsh -NoProfile -File C:/Work/SDEngine/Tools/Watch-Worktrees.ps1` を動かす。出た行にだけ反応する。`COMMIT` は記録だけでよい。`STALL` なら、`/workflows` で、その Workflow の進み具合を見る。止まっていれば、TaskStop で止める。止めたら、同じ引数で起動し直す。Workflow は、未コミットの変更を見て、続きから始める。`END`（30 分の期限）が来たら、Monitor を起動し直す。main へのマージは 1 つずつ行う。

## 1. まとまりの初めに

まとまり（`work/実装計画/未完了/<番号>_<名前>.md`）ごとに行う。

1. **ブランチ:** `pwsh -NoProfile -File Tools/Use-Worktree.ps1 -Slot <1-4> -Branch <割り当てた枝名>`（D-PH-43）。このスクリプトは、worktree が無ければ作る。worktree があれば、ブランチを切り替える（ブランチが無ければ `origin/main` から作る）。そして、`git fetch origin` のあとに `origin/main` を取り込む。要る submodule だけを更新する。`Build/` は残るので、次のビルドは差分で済む。`BUSY`（未コミットの変更がある）なら触らずに、別の slot を使う。`MERGE CONFLICT` なら §3 の 2 と同じに解く。
2. **作業の計画が骨組みなら詳しくする**（04〜15。README の「詳細」の形）。Opus のサブエージェントを、1 つ起動する。そのサブエージェントに、次を渡して書かせる。そのまとまりの要件の作業の計画のファイルの一覧、仕様書、`.claude/rules/spec-writing.md` と README の「詳細」の決まり。決まっていないことは、書かずに「確認したいこと」に残させる。**`main`（`C:\Work\SDEngine`）で**書く。`Test-PlanOrder.ps1`、`Update-DocsIndex.ps1`、`Test-Docs.ps1` を通す。そのファイルだけを、`main` にコミットする。そのあと、worktree で `git merge main`。
3. **作業の計画のレビュー（D-PH-87、D-PH-93、D-PH-94）:** 次に実装する要件の作業の計画が、egm のレビューを通ったかを確かめる。次に実装する要件は、空いた worktree にこれから渡す要件。1 回に 2 件まで。**まとまりの全部の要件を、まとめてレビューしない。** 5 時間の上限に当たるため。`pwsh -NoProfile -File Tools/Docs/Get-PlanReview.ps1 -Group <番号>` を実行し、その要件の行だけを見る。どれも「済み」なら、4 へ進む。作業の単位の要件も、レビューが済んだものだけを `sd-requirement` の `ids` に渡す。次の要件は、渡す前にこの手順をもう一度行う。
   - その要件が「計画なし」なら、2 で作業の計画を書く。そのあと、もう一度 `Get-PlanReview.ps1` を実行する。
   - その要件が「要レビュー」なら、その行をそのまま並べて、`Workflow({ name: 'sd-plan-review', args: { plans: ['<要レビューの行>', ...] } })` を起動する。`sd-plan-review` は、同時に 1 つだけ動かす。Workflow は、egm のレビュー役（`egm-implementation-readiness`、`egm-codebase-details`、`egm-style`。Opus、effort medium。D-PH-93）でレビューする。重い指摘（Blocker、Major）があれば、計画の直し役（`sd-plan-fixer`）が直す。そして、重い指摘を出したレビュー役だけが、もう一度レビューする。再レビューは 1 回まで、直しは 2 回まで。2 回目の直しのあとは、レビューせずに「済み」にする。`egm-style` は最初の 1 回だけ動かす。合否には使わない（D-PH-94）。観点は、egm の基準と `.claude/review/design.md`。`egm-style` の基準は、`.claude/review/style.md`（利用者の出力スタイルと同じ決まり）。終わると、作業の計画の冒頭の表に「計画のレビュー」の行を書いて、work にコミットする。
   - 返ってきた 1 行（`<ID> | <結果> | <回数> | <要約>`）で判定する。`済み` は、次へ。`残った` は、最後の直しで、直し役が反論した重い指摘などが残ったもの。`残った` なら、その要件を `Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: 計画のレビューの指摘が残った"` で保留にする。§4 の報告に書く。`中断` は、その行だけを渡して起動し直す（2 回まで）。利用の上限なら、リセットの時刻まで待ってから起動し直す。
   - 直し役が「確認したいこと」に足した点は、4 で片付ける。
4. **確認したいことを片付ける:** `pwsh -NoProfile -File Tools/Docs/Get-PlanQuestions.ps1 -Group <番号>`。それぞれ、決定記録、仕様書、`.claude/rules/` で答えが決まるかを調べる。決まるものは、作業の計画に、その答えと根拠の ID を書く。**決まらないものを自分で決めない。** その要件と、それに依存する要件は、保留にする。保留は、`Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: <理由>"`（下の「状態の書き換え」）で、補足に書く（development-rules §1）。
5. **任意の要件**（D-PH-22）: FR-RND-09、FR-RND-10、FR-DBG-12、FR-GI-07-SER は、ほかの要件と同じに作る。受け入れ条件は、`work/仕様書/任意/描画.md` にある。FR-GI-08 は作らない。補足は、「保留: 作らない（D-PH-22）」のままにする。
6. `00_全体を通して守るもの.md` の要件は、そのまとまりの要件を作るときに当てはめる。`sd-requirement` の `note` には、関係する 00 の要件 ID を書く。

## 2. 要件ごとに（表の上から、状態が「未着手」のもの。`Get-PlanReady.ps1 -Group <番号>` の「未確定で飛ばす:」の要件は除く。D-PH-73、D-PH-78）

1. **`sd-requirement` を起動する:** `Workflow({ name: 'sd-requirement', args: { ids: ['<ID>'], worktree: '<割り当てた実装用 worktree の絶対パス>', note: '<関係する 00 の要件 ID、§1 の 4 で決まった答え、続きの指示。無ければ「なし」>' } })`。Workflow は、バックグラウンドで動く。終わると、知らせが来る。作業の単位（D-PH-56）の要件は、`ids` に表の順に並べて渡す。前の要件が「判断が要る」「止めた」「中断」なら、Workflow はそこで止まる。
   - worktree ごとに同時に 1 つ。同時実行と待機中の見張りは §0.5 に従う。
   - Workflow の中の流れは、続きの判定、下調べ、実装、状態の欄とコミット、レビュー。下調べは `sd-brief`（Sonnet）。実装は `sd-implementer`（Fable）。下調べが「易」とした要件の実装だけ Opus で、直しは Fable（D-PH-79）。引き継ぎは 3 回まで。状態の欄とコミットは `sd-ops`（Haiku）。レビューは `sd-reviewer`（Opus）。重大と要修正は、直して再レビューする。2 往復まで。
2. **返ってきた 1 行**（`<ID> | <状態> | <コミット> | <要約>`）で判定する。複数の要件を渡したときは、要件ごとの行を 1 行ずつ同じに判定する。渡したのに行が無い要件は、始めていないので、未着手のまま次に回す。判定は、次のとおり:
   - **検証済み / 実装済み・未検証:** 次の要件へ。
   - **判断が要る:** §1 の 4 と同じに、決定記録、仕様書、`.claude/rules/` で答えが決まるか調べる。決まれば、`note` に「続き: 直す内容: <答えと根拠の ID>」を書く。そして、同じ要件で `sd-requirement` を起動し直す。決まらなければ、`git -C <worktree> stash push -u -m "保留: <ID>"` で退避する。そして、`Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: <理由>"` で書く。このスクリプトは、書いたら work にコミットする。決まらないときは、書いたあと、次の要件へ進む。
   - **止めた**: §4 の報告をして終わる。
   - **中断**（サブエージェントが返事を返さなかった。利用の上限など）、返事が 1 行の形でない、または Workflow が失敗したときは、次のとおりにする。`git -C <worktree> status --short` と `git -C <worktree> log -1 --oneline` で、状況を見る。同じ引数で、起動し直す（2 回まで）。利用の上限なら、リセットの時刻まで待ってから起動し直す。それでもだめなら、§4 の報告をして終わる。
3. 実装者が決まっていない点を自分で決めたもの（コミットの本文の `自己解決:` の行。D-PH-41）は、進める役は判定しない。レビュー役が 1 行ずつ判定する。「利用者が決める」とされた行は、コミットの本文に `利用者の判断` で始まる行で残る（D-PH-86）。§4 の報告では、この行を一覧にする。自己解決の行は、数だけを書く。行は `git -C <worktree> log --format=%B main..HEAD | rg "^利用者の判断"` で出す。数は `git -C <worktree> log --format=%B main..HEAD | rg -c "^自己解決:"` で出す。

## 3. まとまりの終わりに

0. **まとまりのレビュー（D-PH-90）:** 要件ごとのレビューが全部済んだら、マージの前に 1 回、まとまり全体をレビューする。`sd-requirement` を `args: { ids: [<まとまりの要件 ID>,...], worktree, note: '続き: まとまりのレビュー: <ID>,<ID>,...' }` で起動する。Workflow は、`sd-group-reviewer`（Fable、effort xhigh）に、`origin/main` からのまとまりの差分全体を見せる。見るのは、要件をまたぐ影響、層の依存の向き、同じ処理の重複、使う側の取り残し、まとまりとしての抜け。重大と要修正は、実装者が直す。直したあと、もう一度レビューする（直しは 2 回まで）。返事は、§2 の 2 と同じに判定する。指摘が残っても、マージは止めない。残った指摘は、§4 の報告に書く。
0.5. **脆弱性のスキャン（D-PH-91）:** まとまりのレビューのあと、マージの前に、`/security-scan` のスキルで、まとまりのブランチの変更をスキャンする。スクリプト `Tools/Invoke-SecurityScan.ps1 -WorkTree <worktree>` を、バックグラウンドで動かす。マージは待たずに進める。差分が攻撃を受けうる場所に触らなければ、スキャンせずに `SECURITY_SCAN SKIP` で終わる。見つかったものは、スクリプトがタスクにする。タスクは、定期テストの FAIL と同じに、関係する要件の `sd-requirement` の直しで直す（§0 の 6）。読むのは、最後の行 `SECURITY_SCAN <語>` だけ。
1. **マージする:** `pwsh -NoProfile -File Tools/Finish-Group.ps1 -WorkTree <worktree>` を実行する（数秒で終わる）。スクリプトは、残ったレビューの確かめ（`origin/main..<ブランチ>` の `レビュー待ち:` の ID から `レビュー済み:` の ID を除く。D-PH-34）と、PR でのマージだけを行う。PR でのマージは、ブランチの push、PR の作成（同じブランチの開いた PR があれば使う）、`gh pr merge --merge`、ローカルの `main` の `git pull --ff-only origin main` の順（D-PH-83）。そのあと、`Tools/Docs/Complete-MergedTasks.ps1` で、ブランチのタスクを済みにする。`git pull` では、`post-merge` のフックがブランチの名前を取れないため。origin のブランチは消さない。全体のテスト（Debug の UI 自動化の全部、Release、画像テスト）は、マージを止めない。全体のテストは、平日 11:00 の定期テストで実行する（D-PH-76）。結果は、§0 の 6 で見る。進める役は、定期テストを起動しない。定期テストの結果が必要な場合は、平日 11:00 の回を待つ。`.claude/hooks/block-scheduled-tests.sh` が、Claude Code からの起動を止める。出力は、最後の行 `FINISH <語>` と終了コードで判定する:
   - `0 MERGED`: 3 へ。
   - `3 REVIEW_PENDING`: 出力の ID をまとめて、`sd-requirement` を `args: { ids: [<ID>,...], worktree, note: '続き: まとめてレビュー: <ID>,<ID>,...' }` で 1 つ起動する。返事は、§2 の 2 と同じに判定する。終わったら、1 をやり直す。
   - `5 MERGE_CONFLICT`: PR は開いたまま。ローカルの `main` は変わっていない。2 の決まりで、ブランチの側で解く。
   - `4 MAIN_BUSY`: GitHub が衝突でない理由でマージを断った。または、`origin` ではマージしたが、ローカルの `main` を fast-forward できなかった（`main` に、ほかのセッションの未コミットの変更がある）。触らずに 10 分おいてやり直す。3 回だめなら報告して終わる。
   - `2 BAD_START`: 出力の理由を直してやり直す。理由は、ブランチでない、`main` にいない、未コミットの変更、fetch、push、PR の作成の失敗、ローカルの `main` にだけあるコミット（D-PH-85）。ローカルの `main` にだけあるコミットは、`fix/<名前>` のブランチに移してから、ローカルの `main` を `origin/main` に戻す。
2. マージの衝突の解き方。衝突は、ブランチの側で解く（D-PH-83 の (4)）。worktree で `git fetch origin` と `git merge origin/main` をして、解いて、マージのコミットをする。そして、1 をやり直す（スクリプトが push し直して、開いた PR をマージする）:
   - docs だけの衝突は、両方の内容を残して直す（決定記録は両方の行を残す）。コードの衝突のうち、両方の変更の意図がはっきりしているものは、両方を残して解く。意図がはっきりしているものは、ビルドのファイル（`.vcxproj`、`.csproj`、`.slnx`）に両方が足したファイルの行と、別々の関数や項目を足しただけの所。解いたら、そのブランチで Debug の `RunTests.bat` を通してからコミットする（D-ENV-16）。同じ所を両方が違う形に書き換えていて、どちらを取るか決められない衝突は、マージを中止する。そして、報告して終わる。マージする前に、相手の worktree で `sd-requirement` が動いていないことを確かめる（作業中の worktree に `main` をマージしない）。
3. マージ後、進める役は [利用者への画像承認の依頼](../../../work/実装計画/未完了/99_人の確認.md#利用者への画像承認の依頼) を実行する。対象がある場合は、一覧を利用者に渡す。返事は待たずに、4 と 5 へ進む。そして、次のまとまりに入る。返事が来たら、そのときに記録と差し戻し対応を行う（D-TST-26）。
4. `main` で `Update-DocsIndex.ps1` と `Test-Docs.ps1` を実行する。そして、この判定で更新したマニフェスト、変更履歴、索引などを、まとめてコミットする。
5. `git branch -d impl/<番号>`。worktree は消さない。次のまとまりで、`Use-Worktree.ps1` が別のブランチに切り替える（D-PH-43）。次のまとまりへ進む（§1）。

## 4. 最後に

すべてのまとまりが終わったら（15 まで）、同じ承認手順で、`main` の未承認画像全体を確認する。そして、未依頼または再判定可能な候補を一覧にして、利用者に渡す。画像ごとの結果、残る利用者の L3、次の項目を報告する。

- まとまりごとの状態の数（`Get-PlanStatus.ps1`）
- 保留にした要件と理由、`stash` に退避したもの（計画のレビューの指摘が残った要件を含む）
- まとまりのレビューで残った指摘（コミットの本文の `残った指摘:`。D-PH-90）
- 脆弱性のスキャンの結果（まとまりごとの `SECURITY_SCAN` の行）と、タスクにしたもの（D-PH-91）
- 未確定事項で作らなかった要件と項目の ID（`Get-PlanReady.ps1` の「未確定で飛ばす:」の行。D-PH-78。利用者が項目を決める）
- 「実装済み・未検証」の要件と理由
- レビュー役が「利用者が決める」とした自己解決の一覧（`利用者の判断` で始まる行。D-PH-86。利用者が後から見直すため）と、自己解決の行の数
- 決まらなかった「確認したいこと」の一覧（利用者が決めるもの）

## 会話を膨らませない決まり（トークンの節約）

- **読むのは、`sd-requirement` の 1 行と、スクリプトの出力だけ。** 実装者の報告、レビューは Workflow の中で閉じる。`test-log.txt` の全文、コードの差分は読まない（必要なら `grep` で該当行だけ）。
- **要件ごとの作業の計画（`work/実装計画/未完了/<番号>_<名前>/<ID>.md`）は読まない。** 実装者とレビュー役が、パスから自分で読む。進める役が要るのは、「確認したいこと」だけ。「確認したいこと」は、`Get-PlanQuestions.ps1` で出す。
- **まとまりのファイル（`work/実装計画/{未完了,完了}/<番号>_<名前>.md`）も、状態を変えるためには読まない。** 全行が検証済みか承認済みのまとまりは、`Set-PlanStatus.ps1` が `完了/` に移す。次の要件は、`Get-PlanStatus.ps1` で出す。状態の書き換えは、スクリプトで行う（状態の書き換え）。読むのは、§1 の初めに冒頭の説明を見るときだけ。
- **状態の書き換え:** `pwsh -NoProfile -File C:\Work\SDEngine\Tools\Docs\Set-PlanStatus.ps1 -Root <worktree> -Id <ID> -Status <状態> [-Note <補足に足す文>]`。状態の欄は、main の `work/`（別リポジトリ）の 1 か所だけにある。スクリプトは、ファイルを書き換えたら、そのファイルを work にコミットする。状態の欄は、worktree のブランチのコミットには入らない。そのため、ブランチを捨てても、状態は戻らない。捨てたときは、同じスクリプトで状態を戻す。`-Root` は前の呼び方のために受け取るが使わない。出力は 1 行。
- 進み具合は、実装計画の状態の欄と git が正。会話が圧縮されたら、§0 の 2 と 4 から状況を取り直して続ける（覚えていることに頼らない）。自動の圧縮の閾値は、`/autocompact` の値に従う（D-PH-82）。圧縮は、何度も起きる前提にする。動いている担当（worktree、要件 ID）と、まとまりの段階は、いつでも `Use-Worktree.ps1 -List`、`Get-PlanStatus.ps1`、`git log main..<枝>` から取り直せるようにする。
- サブエージェントには、ファイルのパスを渡す（中身を貼らない）。返事は 1 行で求める。
- worktree ごとに 1 回に 1 つの Workflow。並列の上限は §0.5 に従う。Workflow には、worktree のパスを渡す。

## してはいけないこと

- 自分でコードを書く。後回しにしたレビューが残ったまま `main` にマージする。
- 決まっていないことを決める。決定記録と仕様書を、利用者の指示なしに書き換える。
- テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で通す（§2.2）。
- ほかのセッションの未コミットの変更をコミットする、戻す、消す。`main` でのコミットは、自分が変えたファイルをパスで指定して行う。
- `max` と `ultra` のエフォートを使う。`main` に push する。force push をする（D-PH-83）。
- SDEngine の `main` に直接コミットする。`main` への変更は、ブランチから PR でマージする。`work/` は対象外（D-PH-85）。
