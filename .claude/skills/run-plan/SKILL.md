---
name: run-plan
description: SDEngine の実装計画（work/実装計画/）を、1 つのプロンプトで最後まで進める（D-PH-09）。Claude Code は進める役をし、未承認の画像を一覧にして利用者に承認を頼む（D-TST-26）。実装と失敗の直しは Fable（下調べが「易」とした要件の実装だけ Opus）、動作検証は Haiku、コードレビューは Opus のサブエージェント（`.claude/agents/sd-*`）に任せる（D-PH-40、D-PH-67、D-PH-71、D-PH-72、D-PH-74、D-PH-79）。要件 1 件の流れは、Workflow の `sd-requirement` が決まった手順で進める（D-PH-73）。「実装計画を最後まで進めて」「/run-plan」と言われたときに使う。
argument-hint: "[開始するまとまりの番号（省略すると Get-PlanStatus の次の要件から）]"
---

# run-plan: 実装計画を最後まで進める

あなたは**進める役**（`.claude/rules/development-rules.md` §3）。自分ではコードを書かない。要件を選び、要件ごとに **Workflow の `sd-requirement`**（`.claude/workflows/sd-requirement.js`。下調べ、実装、動作検証、コミット、レビューを決まった手順で進める）に任せ、返ってきた 1 行を判定し、まとまりの準備とマージをする。要件の中のやり取り（実装者の報告、検証、レビュー）は Workflow の中で閉じ、進める役の会話には入れない（D-PH-73）。**人の返事を待たずに、最後のまとまりまで進める**（D-PH-09）。この作業の中では、コミットとマージを毎回聞かずに行ってよい（利用者が `/run-plan` で頼んだ範囲）。`git push` はしない。

引数: `$ARGUMENTS`

## 0. 始める前に（1 回だけ）

1. `.claude/rules/development-rules.md` を読む。docs 全体は読まない。
2. `pwsh -NoProfile -File Tools/Docs/Get-PlanStatus.ps1 -All` で、次の要件と、着手済み・保留の要件を出す。
3. `work/未確定事項/` が残っていても止めない（D-PH-78）。残る項目の ID（`P-`）を引く要件は、`Get-PlanReady.ps1` が「未確定で飛ばす: <まとまり> <ID> <機能名> <P-ID>」で出す。その要件は作らずに飛ばし（状態は未着手のまま）、§4 の報告に書く。
4. worktree の状態を確かめる: `pwsh -NoProfile -File Tools/Use-Worktree.ps1 -List`（4 つの worktree のブランチ、未コミットの変更の数、main にマージ済みか）。未コミットの変更（busy）があれば、その要件の続きとして、同じ要件で `sd-requirement` を起こす（Workflow が未コミットの変更を見て続きから始める）。**worktree を新しく作らない、消さない**（D-PH-43）。無い worktree は、次の `Use-Worktree.ps1 -Slot` が作る。
5. **ビルドの対象が Arm64 か確かめる（D-ENV-14）:** worktree で `git -C C:\Work\SDEngine-impl grep -n "x64\|vcvars64" -- Directory.Build.props "*.vcxproj" "*.props" Tools Tests/*.bat` に当たりがあれば、まだ x64 のまま。4 で続けた要件をコミットしたあと（無ければすぐ）、次の要件に入る前に、`sd-requirement` に、要件 ID `NFR-01`、補足「続き: 直す内容: D-ENV-14: ビルドの対象を Arm64 だけにする。Directory.Build.props（C# の Platforms と PlatformTarget）、すべての .vcxproj と .props の構成、Tools/sd.ps1、Tools/RunEditor.bat、Tests/RunTests.bat（ほかに git grep で当たったファイルも）の x64（vcvars64.bat、-p:Platform=x64、vswhere の VC.Tools.x86.x64）を Arm64（vcvarsarm64.bat、-p:Platform=ARM64、VC.Tools.ARM64）にする。x64 の構成は残さない。新しい機能は作らない。Debug と Release の両方で RunTests.bat が通ることを確かめる。動作検証の条件は『Debug と Release の RunTests.bat が通り、`Runtime.exe` と `Editor.exe` が Arm64 の exe であること』。コミットのメッセージは『ビルドの対象を Arm64 にした（D-ENV-14）』。NFR-01 の状態の欄は変えない（Set-PlanStatus.ps1 を呼ばない）」を渡す。
6. **定期テストの結果を見る（D-PH-76、D-PH-77、D-TST-36）:** 全体のテストは、平日 11:00 にタスク スケジューラの `SDEngine scheduled tests` が `Tools/Run-ScheduledTests.ps1` で回す（専用の worktree `C:\Work\SDEngine-scheduled`、ブランチ `scheduled-tests`）。`Build/scheduled-results.txt` の最後の行 `SCHEDULED <語>` を見る。
   - `PASS`、`SKIP`（前の回から main が変わっていない）: なにもしない。
   - `TEST_FAIL`: FAIL は `work/タスク/未着手/` に「定期テストの FAIL を直す: ...」のファイルで足され、work にコミット済み（`New-Task.ps1`）。FAIL ごとに関係する要件で `sd-requirement` を起こし、`note` の「続き: 直す内容: <FAIL の行>」で渡して直す（保留と未検証の要件の分を除く。D-PH-33）。直しは全体を回し直さず、落ちた項目と、直しが触ったプロジェクトだけを、落ちた構成で絞って回す（D-PH-51）。直しに着手したら、タスクのファイルの `状態:` を `作業中`、`ブランチ:` を直しのブランチにする。そのブランチを `main` にマージすると、フックが「済み」にして `work/タスク/完了/` に移す。
   - `MAIN_BUSY`、`MERGE_CONFLICT`: 画像の候補のマージができなかった。次の回にやり直すので、続けて 2 回出たら報告する。
   - `BAD_START`: 出力の理由を報告する。
   - 定期テストが画像の候補を main にマージしたあと（結果の `merged` の行）は、§3 の 3 と同じに未承認の画像を一覧にして利用者に渡す（D-TST-26）。

## 0.5 並行して進める（D-PH-34、D-PH-35、D-PH-56）

- 実装専用の worktree は `C:\Work\SDEngine-impl`、`SDEngine-impl2`、`SDEngine-impl3`、`SDEngine-impl4`（slot 1〜4）。各 worktree に同時に 1 要件まで割り当てる。worktree は使い回し、ほかの場所に新しく作らない（D-PH-43）。
- `pwsh -NoProfile -File Tools/Docs/Get-PlanReady.ps1 -Root <worktree> [-Group <番号>] [-Exclude <他で実装中のID>]` で候補を出す。互いに依存せず、同じファイルやクラスを作らない要件を選び、担当にパスとブランチを渡す。ビルドとテストは割り当て先で実行する。
- **作業の単位は分けない（D-PH-56）。** まとまりのファイルの「作業の単位」の節にある要件（同じソースファイルを変えるもの）は、1 つの worktree の 1 つのブランチに割り当て、表の順に 1 要件ずつ続けて作る。単位の一部だけを別の worktree に渡さない。同じファイルを変える要件は `pwsh -NoProfile -File Tools/Docs/Get-PlanFileOverlap.ps1 -Group <番号>` で確かめる（登録のファイルだけの重なりは単位にしない）。
- 同じまとまりを分担する場合の枝名と取り込みは development-rules §5 に従う。**終わりは Workflow の終わりの知らせ（task-notification）で受ける（D-PH-73）。** 返り値の 1 行を §2 の 2 で判定する。固定の時間ごとに `date`、`git status`、`ListAgents` を回して見回らない（そのたびに大きな文脈を読み直すため）。**止まった疑いの見張りは Monitor で行う（D-PH-46）。** Workflow を動かしているあいだは、Monitor ツール（`timeout_ms: 1800000`）で `pwsh -NoProfile -File C:/Work/SDEngine/Tools/Watch-Worktrees.ps1` を動かし、出た行にだけ反応する。`COMMIT` は記録だけでよい。`STALL` は、`/workflows` でその Workflow の進み具合を見て、止まっていれば TaskStop で止め、同じ引数で起こし直す（Workflow は未コミットの変更を見て続きから始める）。`END`（30 分の期限）が来たら、Monitor を起こし直す。main へのマージは 1 つずつ行う。

## 1. まとまりの初めに

まとまり（`work/実装計画/未完了/<番号>_<名前>.md`）ごとに行う。

1. **ブランチ:** `pwsh -NoProfile -File Tools/Use-Worktree.ps1 -Slot <1-4> -Branch <割り当てた枝名>`（D-PH-43）。無ければ worktree を作り、あればブランチを切り替え（無ければ main から作る）、`main` を取り込み、要る submodule だけを更新する。`Build/` は残るので、次のビルドは差分で済む。`BUSY`（未コミットの変更がある）なら触らずに、別の slot を使う。`MERGE CONFLICT` なら §3 の 2 と同じに解く。
2. **作業の計画が骨組みなら詳しくする**（04〜15。README の「詳細」の形）。Opus のサブエージェントを 1 つ起こし、そのまとまりの要件の作業の計画のファイルの一覧、仕様書、`.claude/rules/spec-writing.md` と README の「詳細」の決まりを渡して書かせる。決まっていないことは書かずに「確認したいこと」に残させる。**`main`（`C:\Work\SDEngine`）で**書き、`Test-PlanOrder.ps1`、`Update-DocsIndex.ps1`、`Test-Docs.ps1` を通して、そのファイルだけを `main` にコミットする。そのあと worktree で `git merge main`。
3. **確認したいことを片付ける:** `pwsh -NoProfile -File Tools/Docs/Get-PlanQuestions.ps1 -Group <番号>`。それぞれ、決定記録、仕様書、`.claude/rules/` で答えが決まるかを調べる。決まるものは作業の計画にその答えと根拠の ID を書く。**決まらないものを自分で決めない。** その要件と、それに依存する要件を、`Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: <理由>"`（下の「状態の書き換え」）で補足に書いて飛ばす（development-rules §1）。
4. **任意の要件**（D-PH-22）: FR-RND-09、FR-RND-10、FR-DBG-12、FR-GI-07-SER は、ほかの要件と同じに作る（受け入れ条件は `work/仕様書/任意/描画.md`）。FR-GI-08 は作らない（補足の「保留: 作らない（D-PH-22）」のまま飛ばす）。
5. `00_全体を通して守るもの.md` の要件は、そのまとまりの要件を作るときに当てはめる（`sd-requirement` の `note` に、関係する 00 の要件 ID を書く）。

## 2. 要件ごとに（表の上から、状態が「未着手」のもの。`Get-PlanReady.ps1 -Group <番号>` の「未確定で飛ばす:」の要件は除く。D-PH-73、D-PH-78）

1. **`sd-requirement` を起こす:** `Workflow({ name: 'sd-requirement', args: { ids: ['<ID>'], worktree: '<割り当てた実装用 worktree の絶対パス>', note: '<関係する 00 の要件 ID、§1 の 3 で決まった答え、続きの指示。無ければ「なし」>' } })`。Workflow は裏で動き、終わると知らせが来る。作業の単位（D-PH-56）の要件は `ids` に表の順に並べて渡す（前の要件が「判断が要る」「止めた」「中断」なら、そこで止まる）。
   - worktree ごとに同時に 1 つ。同時実行と待機中の見張りは §0.5 に従う。
   - Workflow の中の流れ: 続きの判定、下調べ（`sd-brief`。Sonnet）、実装（`sd-implementer`。Fable。下調べが「易」とした要件の実装だけ Opus で、直しは Fable。D-PH-79。引き継ぎは 3 回まで）、動作検証（`sd-verifier`。Haiku。FAIL は直して検証し直す。同じ失敗が 3 回で止める）、状態の欄とコミット（`sd-ops`。Haiku）、レビュー（`sd-reviewer`。Opus。重大と要修正は直して再レビュー。2 往復まで）。
2. **返ってきた 1 行**（`<ID> | <状態> | <コミット> | <要約>`）で判定する。複数の要件を渡したときは、要件ごとの行を 1 行ずつ同じに判定する（渡したのに行が無い要件は、始めていないので未着手のまま次に回す）:
   - **検証済み / 実装済み・未検証:** 次の要件へ。
   - **判断が要る:** §1 の 3 と同じに、決定記録、仕様書、`.claude/rules/` で答えが決まるか調べる。決まれば、`note` に「続き: 直す内容: <答えと根拠の ID>」を書いて、同じ要件で `sd-requirement` を起こし直す。決まらなければ、`git -C <worktree> stash push -u -m "保留: <ID>"` で退避し、`Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: <理由>"` で書き（work にすぐコミットされる）、次の要件へ。
   - **止めた**: §4 の報告をして終わる。
   - **中断**（サブエージェントが返事を返さなかった。利用の上限など）、返事が 1 行の形でない、または Workflow が失敗したときは、`git -C <worktree> status --short` と `git -C <worktree> log -1 --oneline` で状況を見て、同じ引数で起こし直す（2 回まで。利用の上限なら、リセットの時刻まで待ってから。それでもだめなら §4 の報告をして終わる）。
3. 実装者が決まっていない点を自分で決めたもの（コミットの本文の `自己解決:` の行。D-PH-41）は、進める役は判定しない。§4 の報告でまとめて一覧にする（`git log main..HEAD --grep="^自己解決:"`）。

## 3. まとまりの終わりに

1. **マージする:** `pwsh -NoProfile -File Tools/Finish-Group.ps1 -WorkTree <worktree>` を実行する（数秒で終わる）。スクリプトは、残ったレビューの確かめ（`レビュー待ち:` の ID から `レビュー済み:` の ID を除く。D-PH-34）と、`main` での `git merge --no-ff` だけを行う。全体のテスト（Debug の UI 自動化の全部、Release、画像テスト）はマージを止めず、平日 11:00 の定期テストで回す（D-PH-76。結果は §0 の 6 で見る）。急いで全体を確かめたいときは、マージのあとに `pwsh -NoProfile -File Tools/Run-ScheduledTests.ps1 -Force` を Bash の `run_in_background` で起こす（画像テストだけで約 15 分）。出力は最後の行 `FINISH <語>` と終了コードで判定する:
   - `0 MERGED`: 3 へ。
   - `3 REVIEW_PENDING`: 出力の ID をまとめて、`sd-requirement` を `args: { ids: [<ID>,...], worktree, note: '続き: まとめてレビュー: <ID>,<ID>,...' }` で 1 つ起こし、返事を §2 の 2 と同じに判定する。終わったら 1 をやり直す。
   - `5 MERGE_CONFLICT`: マージは途中のまま残っている。2 の決まりで解く。
   - `4 MAIN_BUSY`: `main` に、ほかのセッションの未コミットの変更がある。触らずに 10 分おいてやり直す。3 回だめなら報告して終わる。
   - `2 BAD_START`: 出力の理由（ブランチでない、`main` にいない、未コミットの変更）を直してやり直す。
2. マージの衝突の解き方（解いてマージのコミットをしてから 3 へ）:
   - docs だけの衝突は、両方の内容を残して直す（決定記録は両方の行を残す）。コードの衝突は、両方の変更の意図がはっきりしているもの（ビルドのファイル（`.vcxproj`、`.csproj`、`.slnx`）に両方が足したファイルの行、別々の関数や項目を足しただけの所）は、両方を残して解く。解いたら、そのブランチで Debug の `RunTests.bat` を通してからコミットする（D-ENV-16）。同じ所を両方が違う形に書き換えていて、どちらを取るか決められない衝突は、マージを中止して報告して終わる。マージする前に、相手の worktree で `sd-requirement` が動いていないことを確かめる（作業中の worktree に `main` をマージしない）。
3. マージ後、進める役は [利用者への画像承認の依頼](../../../work/実装計画/未完了/99_人の確認.md#利用者への画像承認の依頼) を実行する。対象がある場合は一覧を利用者に渡し、返事を待たずに 4 と 5 へ進んで次のまとまりに入る。返事が来たら、そのときに記録と差し戻し対応を行う（D-TST-26）。
4. `main` で `Update-DocsIndex.ps1` と `Test-Docs.ps1` を実行し、この判定で更新したマニフェスト、変更履歴、索引などをまとめてコミットする。
5. `git branch -d impl/<番号>`（worktree は消さない。次のまとまりで `Use-Worktree.ps1` が別のブランチに切り替える。D-PH-43）。次のまとまりへ（§1）。

## 4. 最後に

すべてのまとまりが終わったら（15 まで）、同じ承認手順で `main` の未承認画像全体を確認し、未依頼または再判定可能な候補を一覧にして利用者に渡す。画像ごとの結果、残る利用者の L3、次の項目を報告する。

- まとまりごとの状態の数（`Get-PlanStatus.ps1`）
- 保留にした要件と理由、`stash` に退避したもの
- 未確定事項で飛ばした要件と項目の ID（`Get-PlanReady.ps1` の「未確定で飛ばす:」の行。D-PH-78。利用者が項目を決める）
- 「実装済み・未検証」の要件と理由
- 実装者が自己解決した点の一覧（コミットの本文の `自己解決:` の行。D-PH-41。利用者が後から見直すため）
- 決まらなかった「確認したいこと」の一覧（利用者が決めるもの）

## 会話を膨らませない決まり（トークンの節約）

- **読むのは、`sd-requirement` の 1 行と、スクリプトの出力だけ。** 実装者の報告、検証の結果、レビューは Workflow の中で閉じる。`test-log.txt` の全文、コードの差分は読まない（必要なら `grep` で該当行だけ）。
- **要件ごとの作業の計画（`work/実装計画/未完了/<番号>_<名前>/<ID>.md`）は読まない。** 実装者と検証のサブエージェントが、パスから自分で読む。進める役が要るのは「確認したいこと」だけで、それは `Get-PlanQuestions.ps1` で出す。
- **まとまりのファイル（`work/実装計画/{未完了,完了}/<番号>_<名前>.md`。全行が検証済みか承認済みのまとまりは、`Set-PlanStatus.ps1` が `完了/` に移す）も、状態を変えるためには読まない。** 次の要件は `Get-PlanStatus.ps1` で出し、状態の書き換えはスクリプトで行う（状態の書き換え）。読むのは、§1 の初めに冒頭の説明を見るときだけ。
- **状態の書き換え:** `pwsh -NoProfile -File C:\Work\SDEngine\Tools\Docs\Set-PlanStatus.ps1 -Root <worktree> -Id <ID> -Status <状態> [-Note <補足に足す文>]`。状態の欄は main の `work/`（別リポジトリ）の 1 か所だけにあり、スクリプトが書き換えたファイルをすぐ work にコミットする。worktree のブランチのコミットには入らないので、ブランチを捨てても状態は戻らない。捨てたときは、同じスクリプトで状態を戻す。`-Root` は前の呼び方のために受け取るが使わない。出力は 1 行。
- 進み具合は、実装計画の状態の欄と git が正。会話が圧縮されたら、§0 の 2 と 4 から状況を取り直して続ける（覚えていることに頼らない）。このプロジェクトでは、文脈を小さく保つために、自動の圧縮を早めに起こす設定にしてある（`.claude/settings.json` の `env`。D-PH-46）。圧縮は何度も起きる前提で、動いている担当（worktree、要件 ID）と、まとまりの段階は、いつでも `Use-Worktree.ps1 -List`、`Get-PlanStatus.ps1`、`git log main..<枝>` から取り直せるようにする。
- サブエージェントには、ファイルのパスを渡す（中身を貼らない）。返事は 1 行で求める。
- worktree ごとに 1 回に 1 つの Workflow。並列の上限は §0.5 に従う。Workflow には、worktree のパスを渡す。

## してはいけないこと

- 自分でコードを書く。後回しにしたレビューが残ったまま `main` にマージする。
- 決まっていないことを決める。決定記録と仕様書を、利用者の指示なしに書き換える。
- テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で通す（§2.2）。
- ほかのセッションの未コミットの変更をコミットする、戻す、消す。`main` でのコミットは、自分が変えたファイルをパスで指定して行う。
- `max` と `ultra` のエフォートを使う。`git push` をする。
