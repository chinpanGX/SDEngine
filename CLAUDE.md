# SDEngine

DX12 の C++23 ランタイム（`Runtime/`）と WPF の C# エディタ（`Editor/`）で作るゲームエンジン。作業用の文書の正は、`work/`（入れ子の別リポジトリ）。作業用の文書は、実装計画、決定記録、仕様書、未確定事項、notes。`work/` は、親の Git には入らない。`work/README.md` から読む。`docs/` は使う人向けの文書だけ。

## 読む順

1. [.claude/rules/development-rules.md](.claude/rules/development-rules.md): 開発の進め方。実装、レビューの順、セッションの分担、禁止事項を扱う
2. [.claude/rules/project-structure.md](.claude/rules/project-structure.md): プロジェクト構成と依存の向き
3. 確定事項の正は `work/仕様書/` とルール。決定の根拠は、`work/1次情報/決定記録.md` と `work/1次情報/草案/03_decisions.md` にある（決定記録が新しい）。根拠のファイルは、ID や言葉で探して（`rg`）、要る行だけを読む。全文は読まない（D-DOC-129）。未確定事項は `work/未確定事項/`。草案は変更しない（`.claude/rules/documents.md`）

確定していない決定や、docs の食い違いに当たったら、実装せずに報告する。

画像テストは、ビジュアルテスト（`Tests/Images/Visual/`）だけ（D-TST-40）。全体のテストと画像テストは、マージを止めない。平日 11:00 の定期テストで実行する。FAIL は、タスクにする（D-PH-76）。golden の承認は、利用者が行う（D-TST-26）。詳細は test-tools.md にある。

実装、直し、コードレビューでは、Claude Code が進める役になる。実装、直し、コードレビューは、Claude のサブエージェントに任せる。要件ごとの動作検証はしない。テストは、定期テストで確かめる（D-PH-40、D-PH-81）。役割は development-rules.md §3 に、手順は `/run-plan` にある。

## ルール

作業のルールは [.claude/rules/](.claude/rules/)（Git に入れる）。`work/` は、SDEngine を clone したあとに、`work/README.md` の手順で別に clone する。worktree のセッションは、`Tools/Setup-WorktreeClaude.ps1` が main の `work/` を読めるようにする。

| ファイル | 内容 | 読み込み（`paths:` に合うファイルを触るとき。正は各ファイルの先頭） |
|---|---|---|
| [build-and-test.md](.claude/rules/build-and-test.md) | ビルドとテストのコマンド、完了の根拠、検証でやってはいけないこと | 常に |
| [test-tools.md](.claude/rules/test-tools.md) | 画像テスト、ヒープ確保、配る一式、x64 に戻す手順、定期テストの中身 | `Tools/**`、`Tests/RunTests.bat`、`Tests/*.ps1`、`Tests/Images/**`、`Tests/Scenes/visual/**`、`Assets/VisualTests/**`、`Tests/VisualCapture/**`、`Tests/tolerances.json`、`.github/**` |
| [files-and-git.md](.claude/rules/files-and-git.md) | ブランチ、言語、文字コード、Git に入れないもの | 常に |
| [development-rules.md](.claude/rules/development-rules.md) | 開発の進め方。実装、レビューの順、役割、ブランチを扱う。`/run-plan` は最初に読む | `work/実装計画/**`、`.claude/skills/**`、`.claude/agents/**`、`.claude/workflows/**` |
| [project-structure.md](.claude/rules/project-structure.md) | プロジェクト構成と依存の向き、ビルドの設定 | `Runtime/**`、`Editor/**`、`Tests/**`、`Assets/**`、`*.slnx`、`*.props`、`*.targets`、`*.vcxproj`、`*.csproj` |
| [documents.md](.claude/rules/documents.md) | 1次情報、仕様書、未確定事項、notes の役割。1次情報のうち、草案は変更しない。決定記録は追記だけ。実装計画は仕様書から作る | `work/**`、`Tools/Docs/**` |
| [wiki.md](.claude/rules/wiki.md) | docs の読み方（index.md から）。履歴は git log。docs を変えたときに実行するスクリプトと検査の内容。一括書き換えの手順 | `work/**`、`Tools/Docs/**` |
| [spec-writing.md](.claude/rules/spec-writing.md) | 仕様書の書き方。冒頭の表、要件の表の列、ID、受け入れ条件、日付を扱う | `work/仕様書/**`、`work/未確定事項/**` |
| [coding-style.md](.claude/rules/coding-style.md) | C++ の命名、エラー処理、整形、コメント | `Runtime/**`、`Tests/Runtime.Tests/**` |
| [cpp-runtime.md](.claude/rules/cpp-runtime.md) | C++ の依存の向き、include、PCH | `Runtime/**`、`Tests/Runtime.Tests/**` |
| [libraries.md](.claude/rules/libraries.md) | 利用ライブラリの一覧（版、使い道）、足し方と版の上げ方 | `External/**`、`.gitmodules`、`Cpp.*.props`、`Cpp.Packages.targets`、`Directory.Packages.props`、`NuGet.config`、`packages.config`、`*.vcxproj`、`*.csproj` |
| [csharp-editor.md](.claude/rules/csharp-editor.md) | C# の層の分け方、NuGet、警告 | `Editor/**`、`Tests/Editor.Tests/**` |
| [batch-files.md](.claude/rules/batch-files.md) | `.bat` は ASCII だけで書く | `*.bat`、`*.cmd` |
