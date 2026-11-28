---
name: clean-branches
description: main にマージ済みのローカルブランチを Tools/Clean-Branches.ps1 で消す。worktree は消さない（D-PH-43）。「マージ済みのブランチを消して」「ブランチを掃除して」「worktree を片付けて」と言われたとき、または /clean-branches と呼ばれたときに使う。
---

# clean-branches: マージ済みのブランチを消す

入口は `Tools/Clean-Branches.ps1`。

1. 下見を実行する（何も変えない）。

   `pwsh -NoProfile -File Tools/Clean-Branches.ps1`

2. 消すブランチ、残すブランチ（worktree で使っているもの）、古い worktree の記録を、利用者に見せる。消すものが 0 件なら、そこで終える。
3. 利用者が消してよいと言ったら、`-Apply` を付けて実行する。

   `pwsh -NoProfile -File Tools/Clean-Branches.ps1 -Apply`

4. 消したブランチの数と、エラーがあればその行を伝える。

## 注意

- worktree は消さない。実装用の 4 つ（`C:\Work\SDEngine-impl`〜`impl4`）は使い回す（D-PH-43）。ほかの worktree（herdr など）も、頼まれないかぎり触らない。
- `git branch -D`（強制）は使わない。マージしていないブランチは消さない。
