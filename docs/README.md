# docs（草案）

どのようなゲームエンジンを作るかをまとめた資料。草案の段階で、細部は実装を始めるときに詰める。

| ファイル | 内容 |
|---|---|
| [development-rules.md](development-rules.md) | 開発の進め方。作業の順序（実装、動作検証、レビュー）、テストの書き方、ブランチと worktree |
| [project-structure.md](project-structure.md) | プロジェクト構成。フォルダ、依存の向き、ビルドの設定 |
| [rules/](rules/) | 作業のルール（ビルドとテスト、C++、C#、バッチファイルなど）。Claude Code は `.claude/rules`（ジャンクション）から読む |
| [00_overview.md](草案/00_overview.md) | 概要。最初に読む |
| [01_requirements.md](草案/01_requirements.md) | 機能要件 |
| [02_wireframes.md](草案/02_wireframes.md) | 画面ワイヤー |
| [03_decisions.md](草案/03_decisions.md) | 確定事項 |
| [04_open_issues.md](草案/04_open_issues.md) | 未確定事項 |
| [05_dev_environment.md](草案/05_dev_environment.md) | 開発環境。必要なツール、現状、作り方、確認のコマンド |
| [DX12_Engine_Plan.md](草案/DX12_Engine_Plan.md) | 計画書 v0.1。クラス設計とデータ構造のスケッチ（§5〜§8）を参照する。§9、§10.4、付録 A は 01〜04 で置き換えた |

食い違うときは 01〜04 を正とする。
