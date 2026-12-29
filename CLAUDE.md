# SDEngine

DX12 の C++23 ランタイム（`Runtime/`）と WPF の C# エディタ（`Editor/`）で作るゲームエンジン。

- 作業用の文書（実装計画、決定記録、仕様書、未確定事項、notes）の正は `work/`。入れ子の別リポジトリで、親の Git には入らない。`work/README.md` から読む。`docs/` は使う人向けの文書だけ。
- 開発の進め方と役割の分担は [development-rules.md](.claude/rules/development-rules.md)、プロジェクト構成は [project-structure.md](.claude/rules/project-structure.md)。
- 確定事項の正は `work/仕様書/` とルール。決定の根拠は `work/1次情報/決定記録.md` と `work/1次情報/草案/03_decisions.md`（決定記録が新しい）。ID や言葉で探して（`rg`）、要る行だけを読む。全文は読まない。
- 草案は変更しない（[documents.md](.claude/rules/documents.md)）。
- 確定していない決定（`work/未確定事項/`）や、docs の食い違いに当たったら、実装せずに報告する。`/run-plan` の中では、development-rules.md §1 に従う。
- 実装、直し、コードレビューは、Claude のサブエージェントに任せる。手順は `/run-plan` にある。
- 画像テストは、ビジュアルテスト（`Tests/Images/Visual/`）だけ。
- 全体のテストと画像テストは、平日 11:00 の定期テストで実行する。マージを止めない。FAIL は、タスクにする。
- golden の承認は、利用者が行う。
- Unity の URP、HDRP、core、uGUI（TextMesh Pro を含む）、UnityCsReference のソースを開かない。`Library/PackageCache` と、Unity のインストール先の `BuiltInPackages` も同じ。作業の計画、レビュー、実装、テストのどれにも、元として使わない（D-CNV-11）。Unity と同じ動きにするときは、公開の文書を読むか、Unity を動かして測る。測った記録は `work/notes/` に残す。

## ルール

`work/` は、clone したあとに `work/README.md` の手順で別に clone する。worktree では、`Tools/Setup-WorktreeClaude.ps1` で main の `work/` を読めるようにする。

| ファイル | 内容 | 読み込み（`paths:` に合うファイルを触るとき。正は各ファイルの先頭） |
|---|---|---|
| [build-and-test.md](.claude/rules/build-and-test.md) | ビルドとテストのコマンド、完了の根拠、検証でやってはいけないこと | 常に |
| [test-tools.md](.claude/rules/test-tools.md) | 画像テスト、ヒープ確保、配る一式、x64 に戻す手順、定期テストの中身 | `Tools/**`、`Tests/RunTests.bat`、`Tests/*.ps1`、`Tests/Images/**`、`Tests/Scenes/visual/**`、`Samples/Demo/Assets/VisualTests/**`、`Tests/VisualCapture/**`、`Tests/tolerances.json`、`.github/**` |
| [files-and-git.md](.claude/rules/files-and-git.md) | ブランチ、言語、文字コード、Git に入れないもの | 常に |
| [development-rules.md](.claude/rules/development-rules.md) | 開発の進め方。実装、レビューの順、役割、ブランチを扱う。`/run-plan` は最初に読む | `work/実装計画/**`、`.claude/skills/**`、`.claude/agents/**`、`.claude/workflows/**` |
| [project-structure.md](.claude/rules/project-structure.md) | プロジェクト構成と依存の向き、ビルドの設定 | `Runtime/**`、`Editor/**`、`Tests/**`、`Samples/**`、`*.slnx`、`*.props`、`*.targets`、`*.vcxproj`、`*.csproj` |
| [documents.md](.claude/rules/documents.md) | 1次情報、仕様書、未確定事項、notes の役割。1次情報のうち、草案は変更しない。決定記録は追記だけ。実装計画は仕様書から作る | `work/**`、`Tools/Docs/**` |
| [wiki.md](.claude/rules/wiki.md) | docs の読み方（index.md から）。履歴は git log。docs を変えたときに実行するスクリプトと検査の内容。一括書き換えの手順 | `work/**`、`Tools/Docs/**` |
| [spec-writing.md](.claude/rules/spec-writing.md) | 仕様書の書き方。冒頭の表、要件の表の列、ID、受け入れ条件、日付を扱う | `work/仕様書/**`、`work/未確定事項/**` |
| [coding-style.md](.claude/rules/coding-style.md) | C++ の命名、エラー処理、整形、コメント | `Runtime/**`、`Tests/Runtime.Tests/**` |
| [cpp-runtime.md](.claude/rules/cpp-runtime.md) | C++ の依存の向き、include、PCH | `Runtime/**`、`Tests/Runtime.Tests/**` |
| [libraries.md](.claude/rules/libraries.md) | 利用ライブラリの一覧（版、使い道）、足し方と版の上げ方 | `External/**`、`.gitmodules`、`Cpp.*.props`、`Cpp.Packages.targets`、`Directory.Packages.props`、`NuGet.config`、`packages.config`、`*.vcxproj`、`*.csproj` |
| [csharp-editor.md](.claude/rules/csharp-editor.md) | C# の層の分け方、NuGet、警告 | `Editor/**`、`Tests/Editor.Tests/**` |
| [batch-files.md](.claude/rules/batch-files.md) | `.bat` は ASCII だけで書く | `*.bat`、`*.cmd` |
