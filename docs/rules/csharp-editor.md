---
paths:
  - "Editor/**"
  - "Tests/Editor.Tests/**"
---

# C#（Editor）

構成は [docs/project-structure.md](../project-structure.md)。

- `Editor.Core` は画面（WPF）に依存しない。ViewModel、コマンド、Undo、メッセージはここに置き、xUnit でテストする。`Editor`（WPF）は画面だけ。
- Editor と Runtime はプロジェクトで参照しない。別プロセスで、TCP/IP のメッセージだけでつなぐ（D-EDT-05）。
- NuGet の版は `Directory.Packages.props` に書く（`.csproj` に `Version` を書かない）。
- 警告はエラー（`TreatWarningsAsErrors`）。Nullable 有効。
- 命名は `.editorconfig` に従う（private フィールドは `_camelCase`、インターフェースは `I` 始まり）。
