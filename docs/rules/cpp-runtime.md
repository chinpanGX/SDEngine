---
paths:
  - "Runtime/**"
  - "Tests/Runtime.Tests/**"
---

# C++（Runtime）

構成と依存の向きは [docs/project-structure.md](../project-structure.md)。

- 依存は `Core <- RenderHardwareInterface <- RenderGraph <- RenderPipeline`、`Core <- Asset <- Scene`、`RenderPipeline -> Asset`、`EditorLink -> Scene、RenderPipeline`（D-ENG-52）。上向きの参照を作らない。**RenderPipeline は Scene を参照しない**（Runtime.exe がつなぐ）。エディタとつなぐ処理は EditorLink に置き、Runtime.exe は `main` と組み立てだけにする（doctest のテストからリンクできるようにするため）。
- include は `Runtime/` からの相対で書く（`#include "Core/Core.h"`）。外部ライブラリは `<>`。
- 各ライブラリは `pch.h`（プリコンパイルヘッダ）を持つ。`.cpp` の先頭で `#include "pch.h"`。
  - **`pch.h` には、重くて変わらないヘッダ（`windows.h`、DirectX 12、STL、外部ライブラリ）を入れる。** 自分のヘッダはよく変わるので入れない（D-ENG-35）。
  - `import std;` は使わない（外部ライブラリが中で STL を読むので速くならず、`#include` との順番でエラーになる。D-ENG-35）。モジュールも今は使わない（D-ENG-36）。
- `d3d12.h` を include するヘッダは RenderHardwareInterface の内側に閉じ込める。公開ヘッダは前方宣言を使う。
- **ビルドの速さを重視する**（D-ENG-35）。公開ヘッダは前方宣言を基本にし、重い実装は `.cpp` に置き、使わない `#include` を書かない。C++ のビルドの時間は `Build/test-results.txt` の結果の行に出る（D-ENG-36）。
- **自己登録に頼るライブラリ（Scene、RenderPipeline、EditorLink。Rendering Debugger のパネルや Renderer Feature の登録も含む）は、Runtime.exe と Runtime.Tests で `/WHOLEARCHIVE` を付けてリンクする。** 付けないと、どこからも参照されない登録の `.obj` をリンカが捨て、登録が消える（FR-ECS-05。D-PH-15）。
- 設定は `Cpp.Common.props`。C++23（D-ENG-32）、`/W4`、`/utf-8`。ライブラリを足したら `SDEngine.slnx` に追加する。
- 命名、エラー処理、整形などのコーディング規約は [coding-style.md](coding-style.md)。
