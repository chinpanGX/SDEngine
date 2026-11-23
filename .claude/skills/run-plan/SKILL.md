---
name: run-plan
description: SDEngine の実装計画（docs/実装計画/）を、1 つのプロンプトで最後まで進める（D-PH-09）。Claude Code は進める役をし、実装・失敗の直し・コードレビューは Codex（Tools/codex.ps1）、動作検証は Sonnet のサブエージェントに任せる（D-PH-21）。Codex の上限のあいだは、実装と直しを Sonnet が、レビューを Opus が代わる（D-PH-27、D-PH-28）。要件 1 件の流れは、要件ごとの Sonnet のサブエージェント（要件の担当）に任せる（D-PH-25）。「実装計画を最後まで進めて」「/run-plan」と言われたときに使う。
argument-hint: "[開始するまとまりの番号（省略すると Get-PlanStatus の次の要件から）]"
---

# run-plan: 実装計画を最後まで進める

あなたは**進める役**（`docs/development-rules.md` §3）。自分ではコードを書かない。要件を選び、要件ごとに**要件の担当**（Sonnet のサブエージェント。手順は [requirement.md](requirement.md)）に任せ、返ってきた 1 行を判定し、まとまりの準備とマージをする。要件の中のやり取り（Codex の報告、検証、レビュー）は要件の担当が受け持ち、進める役の会話には入れない（D-PH-25）。**人の返事を待たずに、最後のまとまりまで進める**（D-PH-09）。この作業の中では、コミットとマージを毎回聞かずに行ってよい（利用者が `/run-plan` で頼んだ範囲）。`git push` はしない。

引数: `$ARGUMENTS`

## 0. 始める前に（1 回だけ）

1. `docs/development-rules.md` と `AGENTS.md` を読む。docs 全体は読まない。
2. `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1 -All` で、次の要件と、着手済み・保留の要件を出す。
3. `docs/未確定事項/` が無いことを確かめる。あれば始めずに報告して終わる（D-PH-09）。
4. worktree の状態を確かめる: `git -C C:\Work\SDEngine-impl status --short` と `git -C C:\Work\SDEngine-impl branch --show-current`。未コミットの変更があれば、その要件の続きとして、要件の担当に同じ要件を渡す（要件の担当が続きから始める）。worktree が無ければ `git worktree add C:\Work\SDEngine-impl -b impl/<番号> main` で作る。
5. **ビルドの対象が Arm64 か確かめる（D-ENV-14）:** worktree で `git -C C:\Work\SDEngine-impl grep -n "x64\|vcvars64" -- Directory.Build.props "*.vcxproj" "*.props" Tools Tests/*.bat` に当たりがあれば、まだ x64 のまま。4 で続けた要件をコミットしたあと（無ければすぐ）、次の要件に入る前に、`pwsh -NoProfile -File Tools/codex.ps1 fix -Id NFR-01 -Note "D-ENV-14: ビルドの対象を Arm64 だけにする。Directory.Build.props（C# の Platforms と PlatformTarget）、すべての .vcxproj と .props の構成、Tools/sd.ps1、Tools/RunEditor.bat、Tests/RunTests.bat（ほかに git grep で当たったファイルも）の x64（vcvars64.bat、-p:Platform=x64、vswhere の VC.Tools.x86.x64）を Arm64（vcvarsarm64.bat、-p:Platform=ARM64、VC.Tools.ARM64）にする。x64 の構成は残さない。新しい機能は作らない。Debug と Release の両方で RunTests.bat が通ることを確かめる"` を background で実行する。そのあと要件の担当に、要件 ID `NFR-01`、補足「続き: 動作検証の条件は『Debug と Release の RunTests.bat が通り、`Runtime.exe` と `Editor.exe` が Arm64 の exe であること』。コミットのメッセージは『ビルドの対象を Arm64 にした（D-ENV-14）』。NFR-01 の状態の欄は変えない（Set-PlanStatus.ps1 を呼ばない）」を渡す。

## 0.5 並行して進める（D-ENV-15、D-PH-33）

- 3 つ目と 4 つ目の worktree `C:\Work\SDEngine-impl3`、`C:\Work\SDEngine-impl4` も使ってよい（D-PH-33、D-PH-34）。空いた worktree には、`pwsh -NoProfile -File docs/tools/Get-PlanReady.ps1 -Root <worktree> [-Group <番号>] [-Exclude <ほかの worktree で作っている ID>]` で出た要件を配る。ブランチは `impl/<番号><英字>`（例: `impl/03c`）で切り、同じまとまりのブランチどうしは、区切りごとに取り込み合う。担当が報告せずに止まっていないかを、10 分ごとに `git -C <worktree> log -1` と `status` で見回り、止まっていれば、すぐに SendMessage で続きを頼む（D-PH-34 の L）。2 つ目と同じ扱いで、作業の計画の「先に要るもの」がそろっている要件だけを回す。担当の補足に worktree のパスとブランチを書く。

- 2 つ目の worktree `C:\Work\SDEngine-impl2` で、先のまとまり（初めは 03）を同時に進める。無ければ `git worktree add C:\Work\SDEngine-impl2 -b impl/<番号> <ブランチ>` で作る（Arm64 化がまだ `main` に無いあいだは `impl/01` から切る）。`Tools/sd.ps1` と `RunTests.bat` はその worktree の中で実行する。`-WorkTree C:\Work\SDEngine-impl2` を付けて `Tools/codex.ps1` を呼ぶ。
- 2 つ目では、作業の計画の「先に要るもの」の要件がまだ `main` に入っていない要件を飛ばし（状態は未着手のまま。保留にはしない）、`main` に入ったら `git -C C:\Work\SDEngine-impl2 merge main` して作る。
- 1 つ目の worktree が、2 つ目で進めているまとまりの番号に来たら、そのまとまりは飛ばして次へ進む。
- まとまりの終わり（§3）は worktree ごとに行う。`main` へのマージは 1 つずつ。

## 1. まとまりの初めに

まとまり（`docs/実装計画/<番号>_<名前>.md`）ごとに行う。

1. **ブランチ:** worktree で `git -C C:\Work\SDEngine-impl switch -c impl/<番号> main`（前のまとまりはマージ済みのはず。すでにあれば、それに切り替えて `git merge main`）。
2. **作業の計画が骨組みなら詳しくする**（04〜15。README の「詳細」の形）。Opus のサブエージェントを 1 つ起こし、そのまとまりの要件の作業の計画のファイルの一覧、仕様書、`docs/rules/spec-writing.md` と README の「詳細」の決まりを渡して書かせる。決まっていないことは書かずに「確認したいこと」に残させる。**`main`（`C:\Work\SDEngine`）で**書き、`Test-PlanOrder.ps1`、`Update-DocsIndex.ps1`、`Test-Docs.ps1` を通して、そのファイルだけを `main` にコミットする。そのあと worktree で `git merge main`。
3. **確認したいことを片付ける:** `pwsh -NoProfile -File docs/tools/Get-PlanQuestions.ps1 -Group <番号>`。それぞれ、決定記録、仕様書、`docs/rules/` で答えが決まるかを調べる。決まるものは作業の計画にその答えと根拠の ID を書く。**決まらないものを自分で決めない。** その要件と、それに依存する要件を、`Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: <理由>"`（下の「状態の書き換え」）で補足に書いて飛ばす（development-rules §1）。
4. **任意の要件**（D-PH-22）: FR-RND-09、FR-RND-10、FR-DBG-12、FR-GI-07-SER は、ほかの要件と同じに作る（受け入れ条件は `docs/仕様書/任意/描画.md`）。FR-GI-08 は作らない（補足の「保留: 作らない（D-PH-22）」のまま飛ばす）。
5. `00_全体を通して守るもの.md` の要件は、そのまとまりの要件を作るときに当てはめる（Codex への `-Note` に、関係する 00 の要件 ID を書く）。

## 2. 要件ごとに（表の上から、状態が「未着手」のもの。D-PH-25）

1. **要件の担当を起こす:** Agent ツールで、`model: sonnet`、`subagent_type: general-purpose`、**`run_in_background: true`** で 1 つ起こす。プロンプトは次の形だけにする（中身を貼らない）:
   ```
   C:\Work\SDEngine\.claude\skills\run-plan\requirement.md を読み、その手順に従う。
   要件 ID: <ID>
   worktree: <C:\Work\SDEngine-impl か C:\Work\SDEngine-impl2>
   補足: <関係する 00 の要件 ID、§1 の 3 で決まった答え、続きの指示。無ければ「なし」>
   ```
   - worktree ごとに同時に 1 つ。2 つの worktree の担当を同時に動かしてよい（D-ENV-15）。終わりの知らせを待つあいだは何もしない。
2. **返ってきた 1 行**（`<ID> | <状態> | <コミット> | <要約>`）で判定する:
   - **検証済み / 実装済み・未検証:** 次の要件へ。
   - **判断が要る:** §1 の 3 と同じに、決定記録、仕様書、`docs/rules/` で答えが決まるか調べる。決まれば、補足に「続き: 直す内容: <答えと根拠の ID>」を書いて、同じ要件で要件の担当を起こし直す。決まらなければ、`git -C <worktree> stash push -u -m "保留: <ID>"` で退避し、`Set-PlanStatus.ps1 -Id <ID> -Status 未着手 -Note "保留: <理由>"` で書いてコミットし、次の要件へ。
   - **止めた**（Codex が起動しない）: §4 の報告をして終わる。
   - 返事が 1 行の形でない、または返事が無いときは、`git -C <worktree> status --short` と `git -C <worktree> log -1 --oneline` で状況を見て、同じ要件で起こし直す（2 回まで。それでもだめなら §4 の報告をして終わる）。
3. Codex が上限のときは、要件の担当が実装と直しを Sonnet の代わりの実装者に、レビューを Opus の代わりのレビュー役に任せる（D-PH-27、D-PH-28）。前の決まりで後回しにしたレビューが残っていれば（返事の要約が「レビュー待ち。」で始まる）、次の要件へ進み、§3 の 0 で行う。上限のあいだも、2 つの worktree の担当を同時に動かしてよい。

## 3. まとまりの終わりに

0. **後回しにしたレビュー（D-PH-27）:** `git -C <worktree> log main..HEAD --format=%B` の、`レビュー待ち: <ID>` の行の ID から、`レビュー済み: <ID>` の行がある ID を除いたものが残り。残りの要件をまとめて、補足「続き: まとめてレビュー: <ID>,<ID>,...」で要件の担当を 1 つ起こし、返事を §2 の 2 と同じに判定する（D-PH-29。差分 200 行以下の要件は、要件ごとのレビューをせず、ここでまとめて見る）。Codex がまだ上限なら、担当が Opus の代わりのレビュー役に頼む（D-PH-28）。残りが無くなってから 1 へ。
1. worktree で `cmd /c Tests\RunTests.bat Debug` と `cmd /c Tests\RunTests.bat Release` を、絞り込み無し（UI 自動化も全部）で実行し、結果を確かめる（保留と未検証の要件の分を除いて PASS であること。D-PH-33）。落ちたら、関係する要件の担当を「続き: 直す内容」で起こして直す。
2. `main`（`C:\Work\SDEngine`）で `git merge --no-ff impl/<番号>`。
   - docs だけの衝突は、両方の内容を残して直す（決定記録は両方の行を残す）。コードの衝突は、両方の変更の意図がはっきりしているもの（ビルドのファイル（`.vcxproj`、`.csproj`、`.slnx`）に両方が足したファイルの行、別々の関数や項目を足しただけの所）は、両方を残して解く。解いたら、そのブランチで Debug の `RunTests.bat` を通してからコミットする（D-ENV-16）。同じ所を両方が違う形に書き換えていて、どちらを取るか決められない衝突は、マージを中止して報告して終わる。マージする前に、相手の worktree で要件の担当が動いていないことを確かめる（作業中の worktree に `main` をマージしない）。
   - `main` に、ほかのセッションの未コミットの変更があってマージできないときは、触らずに 10 分おいてやり直す。3 回だめなら報告して終わる。
3. `main` で `Update-DocsIndex.ps1` と `Test-Docs.ps1`。直したら、そのファイルだけをコミットする。
4. `git branch -d impl/<番号>`。次のまとまりへ（§1）。

## 4. 最後に

すべてのまとまりが終わったら（15 まで）、`99_人の確認.md` は**行わずに**、次を報告して終わる:

- まとまりごとの状態の数（`Get-PlanStatus.ps1`）
- 保留にした要件と理由、`stash` に退避したもの
- 「実装済み・未検証」の要件と理由
- 決まらなかった「確認したいこと」の一覧（利用者が決めるもの）

## 会話を膨らませない決まり（トークンの節約）

- **読むのは、要件の担当の 1 行と、スクリプトの出力だけ。** Codex の報告、検証の結果、レビューは要件の担当が読む。Codex の `.log`、`test-log.txt` の全文、コードの差分は読まない（必要なら `grep` で該当行だけ）。
- **要件ごとの作業の計画（`docs/実装計画/<番号>_<名前>/<ID>.md`）は読まない。** Codex と検証のサブエージェントが、パスから自分で読む。進める役が要るのは「確認したいこと」だけで、それは `Get-PlanQuestions.ps1` で出す。
- **まとまりのファイル（`docs/実装計画/<番号>_<名前>.md`）も、状態を変えるためには読まない。** 次の要件は `Get-PlanStatus.ps1` で出し、状態の書き換えはスクリプトで行う（状態の書き換え）。読むのは、§1 の初めに冒頭の説明を見るときだけ。
- **状態の書き換え:** `pwsh -NoProfile -File C:\Work\SDEngine\docs\tools\Set-PlanStatus.ps1 -Root <worktree> -Id <ID> -Status <状態> [-Note <補足に足す文>]`。worktree のブランチにまだこのスクリプトが無くても動くよう、`main` のスクリプトを `-Root` で worktree に向けて呼ぶ。出力は 1 行。
- 進み具合は、実装計画の状態の欄と git が正。会話が圧縮されたら、§0 の 2 と 4 から状況を取り直して続ける（覚えていることに頼らない）。
- サブエージェントには、ファイルのパスを渡す（中身を貼らない）。返事は 1 行で求める。
- Codex は worktree ごとに 1 回に 1 要件。同時に最大 2 つ（`C:\Work\SDEngine-impl` と `C:\Work\SDEngine-impl2`。D-ENV-15）。要件の担当には、worktree のパスを渡す（担当が `-WorkTree` を付けて Codex を呼ぶ）。

## してはいけないこと

- 自分でコードを書く。後回しにしたレビューが残ったまま `main` にマージする。
- 決まっていないことを決める。決定記録と仕様書を、利用者の指示なしに書き換える。
- テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で通す（§2.2）。
- ほかのセッションの未コミットの変更をコミットする、戻す、消す。`main` でのコミットは、自分が変えたファイルをパスで指定して行う。
- `max` と `ultra` のエフォートを使う。`git push` をする。
