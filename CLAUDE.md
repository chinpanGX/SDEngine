# SDEngine

DX12 の C++23 ランタイム（`Runtime/`）と WPF の C# エディタ（`Editor/`）で作るゲームエンジン。docs が正。`docs/README.md` から読む。

## 読む順

1. [docs/development-rules.md](docs/development-rules.md): 開発の進め方（実装、動作検証、レビューの順、セッションの分担、禁止事項）
2. [docs/project-structure.md](docs/project-structure.md): プロジェクト構成と依存の向き
3. `docs/1次情報/決定記録.md` と `docs/1次情報/草案/03_decisions.md`（確定事項。決定記録が新しい）、`docs/未確定事項/`（未確定事項）。草案は変更しない（`docs/rules/documents.md`）

確定していない決定や、docs の食い違いに当たったら、実装せずに報告する。

画像テストの合否は、平均絶対誤差と最大誤差の許容値で自動で決める（D-TST-27）。画像テストは `Tools/Test-Images.ps1` で回し、承認済みの画像の FAIL だけを失敗とする（D-PH-69）。全体のテストと画像テストは、マージを止めず、平日 11:00 の定期テスト（`Tools/Run-ScheduledTests.ps1`）で回し、FAIL は `docs/notes/タスク一覧.md` に足す（D-PH-76）。golden の承認は、golden を作るときと変えるときだけ利用者が行い、進める役は定期テストが候補をマージしたあとに未承認の候補を一覧にして渡し、待たずに進む（D-TST-26）。実装、直し、動作検証、コードレビューは、Claude Code が進める役になり、Claude のサブエージェントに任せる（D-PH-40。役割は development-rules.md §3、手順は `/run-plan`）。

## ルール

作業のルールの実体は [docs/rules/](docs/rules/)（wiki で読める）。`.claude/rules` は、そこへのジャンクション（Git には入れない）で、Claude Code はここから読む。clone したら、リポジトリの直下で `New-Item -ItemType Junction -Path .claude\rules -Target docs\rules`（PowerShell。管理者権限は要らない）で作る。

| ファイル | 内容 | 読み込み |
|---|---|---|
| [build-and-test.md](docs/rules/build-and-test.md) | ビルドとテストのコマンド、完了の根拠、検証でやってはいけないこと | 常に |
| [files-and-git.md](docs/rules/files-and-git.md) | ブランチ、言語、文字コード、Git に入れないもの | 常に |
| [documents.md](docs/rules/documents.md) | 1次情報（草案は変更しない、決定記録は追記だけ）、仕様書、未確定事項、notes の役割。実装計画は仕様書から作る | 常に |
| [wiki.md](docs/rules/wiki.md) | docs の読み方（index.md から）、履歴は git log、docs を変えたときに実行するスクリプトと検査の内容、一括書き換えの手順 | 常に |
| [spec-writing.md](docs/rules/spec-writing.md) | 仕様書の書き方（冒頭の表、要件の表の列、ID、受け入れ条件、日付） | `docs/仕様書/**`、`docs/未確定事項/**` を触るとき |
| [coding-style.md](docs/rules/coding-style.md) | C++ の命名、エラー処理、整形、コメント | `Runtime/**` を触るとき |
| [cpp-runtime.md](docs/rules/cpp-runtime.md) | C++ の依存の向き、include、PCH | `Runtime/**` を触るとき |
| [libraries.md](docs/rules/libraries.md) | 利用ライブラリの一覧（版、使い道）、足し方と版の上げ方 | `External/**`、`*.props`、`packages.config`、`*.vcxproj`、`*.csproj` を触るとき |
| [csharp-editor.md](docs/rules/csharp-editor.md) | C# の層の分け方、NuGet、警告 | `Editor/**` を触るとき |
| [batch-files.md](docs/rules/batch-files.md) | `.bat` は ASCII だけで書く | `*.bat` を触るとき |
