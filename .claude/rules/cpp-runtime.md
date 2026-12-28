---
paths:
  - "Runtime/**"
  - "Tests/Runtime.Tests/**"
---

# C++（Runtime）

構成と依存の向きは [project-structure.md](project-structure.md)。

- 依存は `Core <- RenderHardwareInterface <- RenderGraph <- RenderPipeline`、`Core <- Asset <- Scene`、`Core <- Physics <- Scene`、`Core <- Audio <- Scene`、`RenderPipeline -> Asset`、`EditorLink -> Scene、RenderPipeline、Audio`（D-ENG-52）。上向きの参照を作らない。**RenderPipeline は Scene を参照しない**。RenderPipeline と Scene は、Runtime.exe がつなぐ。エディタとつなぐ処理は、EditorLink に置く。Runtime.exe は、`main` と組み立てだけにする。こうするのは、doctest のテストからリンクできるようにするため。
- include は `Runtime/` からの相対で書く（`#include "Core/Core.h"`）。外部ライブラリは `<>`。
- 各ライブラリは `pch.h`（プリコンパイルヘッダ）を持つ。`.cpp` の先頭で `#include "pch.h"`。
  - **`pch.h` には、重くて変わらないヘッダを入れる。** 重くて変わらないヘッダは、`windows.h`、DirectX 12、STL、外部ライブラリ。自分のヘッダはよく変わるので入れない（D-ENG-35）。
  - `import std;` は使わない。外部ライブラリは、中で STL を読む。そのため、速くならず、`#include` との順番でエラーになる（D-ENG-35）。モジュールも、今は使わない（D-ENG-36）。
- `d3d12.h` を include するヘッダは RenderHardwareInterface の内側に閉じ込める。公開ヘッダは前方宣言を使う。
- **ビルドの速さを重視する**（D-ENG-35）。公開ヘッダは、前方宣言を基本にする。重い実装は、`.cpp` に置く。使わない `#include` は書かない。C++ のビルドの時間は `Build/test-results.txt` の結果の行に出る（D-ENG-36）。
- **自己登録に頼るライブラリは、Runtime.exe と Runtime.Tests で `/WHOLEARCHIVE` を付けてリンクする。** 自己登録に頼るライブラリは、Scene、RenderPipeline、EditorLink。自己登録には、Rendering Debugger のパネルや Renderer Feature の登録も含む。付けないと、どこからも参照されない登録の `.obj` を、リンカが捨てる。その結果、登録が消える（FR-ECS-05。D-PH-15）。
- 設定は `Cpp.Common.props`。C++23（D-ENG-32）、`/W4`、`/utf-8`。ライブラリを足したら `SDEngine.slnx` に追加する。
- 命名、エラー処理、整形などのコーディング規約は [coding-style.md](coding-style.md)。
