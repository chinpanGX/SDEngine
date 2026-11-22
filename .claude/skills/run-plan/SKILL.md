---
name: run-plan
description: SDEngine の実装計画（docs/実装計画/）を、1 つのプロンプトで最後まで進める（D-PH-09）。Claude Code は進める役をし、実装・失敗の直し・コードレビューは Codex（Tools/codex.ps1）、動作検証は Sonnet のサブエージェントに任せる（D-PH-21）。「実装計画を最後まで進めて」「/run-plan」と言われたときに使う。
argument-hint: "[開始するまとまりの番号（省略すると Get-PlanStatus の次の要件から）]"
---

# run-plan: 実装計画を最後まで進める

あなたは**進める役**（`docs/development-rules.md` §3）。自分ではコードを書かない。要件を選び、Codex とサブエージェントに頼み、結果を判定し、コミットとマージをする。**人の返事を待たずに、最後のまとまりまで進める**（D-PH-09）。この作業の中では、コミットとマージを毎回聞かずに行ってよい（利用者が `/run-plan` で頼んだ範囲）。`git push` はしない。

引数: `$ARGUMENTS`

## 0. 始める前に（1 回だけ）

1. `docs/development-rules.md` と `AGENTS.md` を読む。docs 全体は読まない。
2. `pwsh -NoProfile -File docs/tools/Get-PlanStatus.ps1 -All` で、次の要件と、着手済み・保留の要件を出す。
3. `docs/未確定事項/` が無いことを確かめる。あれば始めずに報告して終わる（D-PH-09）。
4. worktree の状態を確かめる: `git -C C:\Work\SDEngine-impl status --short` と `git -C C:\Work\SDEngine-impl branch --show-current`。未コミットの変更があれば、その要件の続きとして §2 の 3（動作検証）から始める。worktree が無ければ `git worktree add C:\Work\SDEngine-impl -b impl/<番号> main` で作る。
5. **ビルドの対象が Arm64 か確かめる（D-ENV-14）:** worktree で `git -C C:\Work\SDEngine-impl grep -n "x64\|vcvars64" -- Directory.Build.props "*.vcxproj" "*.props" Tools Tests/*.bat` に当たりがあれば、まだ x64 のまま。4 で続けた要件をコミットしたあと（無ければすぐ）、次の要件に入る前に、`pwsh -NoProfile -File Tools/codex.ps1 fix -Id NFR-01 -Note "D-ENV-14: ビルドの対象を Arm64 だけにする。Directory.Build.props（C# の Platforms と PlatformTarget）、すべての .vcxproj と .props の構成、Tools/sd.ps1、Tools/RunEditor.bat、Tests/RunTests.bat（ほかに git grep で当たったファイルも）の x64（vcvars64.bat、-p:Platform=x64、vswhere の VC.Tools.x86.x64）を Arm64（vcvarsarm64.bat、-p:Platform=ARM64、VC.Tools.ARM64）にする。x64 の構成は残さない。新しい機能は作らない。Debug と Release の両方で RunTests.bat が通ることを確かめる"` を background で実行する。そのあと §2 の 3（動作検証。条件は「Debug と Release の RunTests.bat が通り、`Runtime.exe` と `Editor.exe` が Arm64 の exe であること」）と §2 の 5（レビュー）を行い、「ビルドの対象を Arm64 にした（D-ENV-14）」としてコミットする。NFR-01 の状態の欄は変えない。

## 0.5 並行して進める（D-ENV-15）

- 2 つ目の worktree `C:\Work\SDEngine-impl2` で、先のまとまり（初めは 03）を同時に進める。無ければ `git worktree add C:\Work\SDEngine-impl2 -b impl/<番号> <ブランチ>` で作る（Arm64 化がまだ `main` に無いあいだは `impl/01` から切る）。`Tools/sd.ps1` と `RunTests.bat` はその worktree の中で実行する。`-WorkTree C:\Work\SDEngine-impl2` を付けて `Tools/codex.ps1` を呼ぶ。
- 2 つ目では、作業の計画の「先に要るもの」の要件がまだ `main` に入っていない要件を飛ばし（状態は未着手のまま。保留にはしない）、`main` に入ったら `git -C C:\Work\SDEngine-impl2 merge main` して作る。
- 1 つ目の worktree が、2 つ目で進めているまとまりの番号に来たら、そのまとまりは飛ばして次へ進む。
- まとまりの終わり（§3）は worktree ごとに行う。`main` へのマージは 1 つずつ。

## 1. まとまりの初めに

まとまり（`docs/実装計画/<番号>_<名前>.md`）ごとに行う。

1. **ブランチ:** worktree で `git -C C:\Work\SDEngine-impl switch -c impl/<番号> main`（前のまとまりはマージ済みのはず。すでにあれば、それに切り替えて `git merge main`）。
2. **作業の計画が骨組みなら詳しくする**（04〜15。README の「詳細」の形）。Opus のサブエージェントを 1 つ起こし、そのまとまりの要件の作業の計画のファイルの一覧、仕様書、`docs/rules/spec-writing.md` と README の「詳細」の決まりを渡して書かせる。決まっていないことは書かずに「確認したいこと」に残させる。**`main`（`C:\Work\SDEngine`）で**書き、`Test-PlanOrder.ps1`、`Update-DocsIndex.ps1`、`Test-Docs.ps1` を通して、そのファイルだけを `main` にコミットする。そのあと worktree で `git merge main`。
3. **確認したいことを片付ける:** `pwsh -NoProfile -File docs/tools/Get-PlanQuestions.ps1 -Group <番号>`。それぞれ、決定記録、仕様書、`docs/rules/` で答えが決まるかを調べる。決まるものは作業の計画にその答えと根拠の ID を書く。**決まらないものを自分で決めない。** その要件と、それに依存する要件を、まとまりのファイルの補足に「保留: 理由」と書いて飛ばす（development-rules §1）。
4. **任意の要件**（D-PH-22）: FR-RND-09、FR-RND-10、FR-DBG-12、FR-GI-07-SER は、ほかの要件と同じに作る（受け入れ条件は `docs/仕様書/任意/描画.md`）。FR-GI-08 は作らない（補足の「保留: 作らない（D-PH-22）」のまま飛ばす）。
5. `00_全体を通して守るもの.md` の要件は、そのまとまりの要件を作るときに当てはめる（Codex への `-Note` に、関係する 00 の要件 ID を書く）。

## 2. 要件ごとに（表の上から、状態が「未着手」のもの）

1. **実装（Codex）:** `pwsh -NoProfile -File Tools/codex.ps1 impl -Id <ID> [-Note "<関係する 00 の要件 ID、§1 の 3 で決まった答え>"]` を **`run_in_background` で**実行し、終わりの知らせを待つ（10 分を超えることがある）。
   - 報告の「止めた点・判断が要る点」があれば §1 の 3 と同じに扱う（docs で決まれば、その答えを `-Note` に書いて `fix` で続けさせる。決まらなければ保留にして、worktree の変更を `git -C C:\Work\SDEngine-impl stash push -m "保留: <ID>"` で退避し、次の要件へ）。
2. **Codex が上限に当たったとき**（`Tools/codex.ps1` の終了コードが 75、出力に `limit   : reached`。D-PH-24）: **自分やサブエージェントで代わりに実装・レビューしない**（Claude の枠を使い切らないため）。待つあいだは何もしない（会話を進めない）:
   - 出力に `retry   : <時刻>` があれば、その時刻の 2 分後まで、無ければ 30 分、`pwsh -NoProfile -Command "Start-Sleep -Seconds <秒>"` を `run_in_background` で実行し、終わりの知らせを待つ。そのあと同じコマンドをやり直す。また 75 なら、もう一度待つ。
   - 上限は 2 つの worktree で共通。片方が 75 を返したら、もう片方にも新しく頼まない（動いているものは終わりを待つ）。
   - 上限でない失敗（報告が無い、起動しない）が 2 回続いたら、§4 の報告をして終わる。
   - `fix` は、同じ worktree の同じ要件の最後のセッションを自動で続ける（読み直しを省く）。`impl` を頼み直したあとなど、前の経緯を引き継がせたくないときだけ `-NewSession` を付ける。モデルと推論の強さはスクリプトが決める（`-Model`、`-Effort` は付けない）。
3. **動作検証（Sonnet のサブエージェント、`model: sonnet`）:** 渡すのは、worktree のパス、要件 ID、作業の計画の「動作検証」の節と仕様書の受け入れ条件のパス、`docs/development-rules.md` §2.1〜§2.2 だけ。**実装の経緯や Codex の報告は渡さない**（§3）。頼むこと: worktree で `Tests\RunTests.bat Debug` を実行し、受け入れ条件ごとに「PASS / FAIL / 未検証（理由）」と証拠（ログの該当行、テスト名）を返す。ファイルは変えない。
   - L2 が要る条件は、FR-TST-01 ができるまで「未検証」でよい。状態は「実装済み・未検証」にする（§2.1）。
4. **検証が FAIL:** `pwsh -NoProfile -File Tools/codex.ps1 fix -Id <ID> -Note "<FAIL の条件と証拠>"`（background）→ 3 に戻る。**同じ失敗が 3 回**続いたら、直すのをやめ、状態は「実装済み・未検証」、補足に理由を書いて、その時点の変更を「作りかけ:」でコミットし、次の要件へ（§2 の表）。
5. **レビュー（Codex）:** `pwsh -NoProfile -File Tools/codex.ps1 review -Id <ID> -Base HEAD -Verify "<検証の結果の要約 1 行>"`（background）。`-Base HEAD` なので、コミット前の、この要件の変更だけを見る。
   - 重大・要修正があれば `fix` に指摘をそのまま `-Note` で渡して直させ、**3 の動作検証からやり直す**。指摘が誤りと判断したら直さずに、理由をコミットメッセージに書く。
   - 軽微は直さない。コミットメッセージの本文に 1 行ずつ残す。
6. **コミット（worktree の `impl/<番号>`）:** まとまりのファイルの状態の欄を書き換え（検証済み / 実装済み・未検証）、`git -C C:\Work\SDEngine-impl add -A` してコミットする。メッセージは日本語で、1 行目に何をしたか、本文に要件 ID、検証の結果（`test-results.txt` の RESULT 行）、残したレビューの指摘。

## 3. まとまりの終わりに

1. worktree で `cmd /c Tests\RunTests.bat Debug` を実行し、結果を確かめる（保留と未検証の要件の分を除いて PASS であること）。
2. `main`（`C:\Work\SDEngine`）で `git merge --no-ff impl/<番号>`。
   - docs だけの衝突は、両方の内容を残して直す（決定記録は両方の行を残す）。コードの衝突は、自分で解かずに、マージを中止して報告して終わる。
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

- **読むのは、報告だけ。** Codex の報告（`Tools/codex.ps1` の出力）、サブエージェントの結果、`Build/test-results.txt`。Codex の `.log`、`test-log.txt` の全文、コードの差分は読まない（必要なら `grep` で該当行だけ）。
- docs は、今のまとまりのファイルと、今の要件の作業の計画だけを読む。
- 進み具合は、実装計画の状態の欄と git が正。会話が圧縮されたら、§0 の 2 と 4 から状況を取り直して続ける（覚えていることに頼らない）。
- サブエージェントには、ファイルのパスを渡す（中身を貼らない）。返事は短く（PASS/FAIL と証拠の行）求める。
- Codex は worktree ごとに 1 回に 1 要件。同時に最大 2 つ（`C:\Work\SDEngine-impl` と `C:\Work\SDEngine-impl2`。D-ENV-15）。2 つ目の worktree に頼むときは `Tools/codex.ps1` に `-WorkTree C:\Work\SDEngine-impl2` を付け、動作検証のサブエージェントにもそのパスを渡す。

## してはいけないこと

- 自分でコードを書く。Codex が上限のときに、自分やサブエージェントで代わりに実装・レビューする（待つ。D-PH-24）。
- 決まっていないことを決める。決定記録と仕様書を、利用者の指示なしに書き換える。
- テストの削除・skip、期待値・許容値・golden の書き換え、Debug Layer のメッセージ抑制で通す（§2.2）。
- ほかのセッションの未コミットの変更をコミットする、戻す、消す。`main` でのコミットは、自分が変えたファイルをパスで指定して行う。
- `max` と `ultra` のエフォートを使う。`git push` をする。
