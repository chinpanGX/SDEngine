# SDEngine

DX12 の C++20 ランタイム（`Runtime/`）と WPF の C# エディタ（`Editor/`）で作るゲームエンジン。docs が正。`docs/README.md` から読む。

## 必ず読む

- 開発の進め方（実装、動作検証、レビューの順、セッションの分担、禁止事項）: [docs/development-rules.md](docs/development-rules.md)
- プロジェクト構成と依存の向き: [docs/project-structure.md](docs/project-structure.md)
- 確定事項: `docs/草案/03_decisions.md`。未確定事項: `docs/草案/04_open_issues.md`

確定していない決定や、docs の食い違いに当たったら、実装せずに報告する。

## ビルドとテスト

- まとめて実行: `Tests\RunTests.bat [Debug|Release]`（L0 ビルドと L1 単体テスト。L2 画像テストは M1-02 まで SKIP）。結果は `Build/test-results.txt`、全ログは `Build/test-log.txt`。
- C++ は `vcvars64.bat` を呼んでから `msbuild`。C# は `dotnet build`。`dotnet build` は `.vcxproj` をビルドできない。
- 完了を宣言する前に、`RunTests.bat` の結果を出す。実行していないものは「未検証」と書く。

## 規約

- ブランチは `main`。コミットメッセージとコメントは日本語。
- 文字コードは UTF-8（BOM なし）、改行は LF（`.bat` と `.sln` 系は CRLF）。`.editorconfig` に従う。
- **`.bat` は ASCII だけで書く**（cmd は ANSI コードページで読む）。
- C++ の命名などのコーディング規約は未決（`docs/development-rules.md` §6）。
