---
paths:
  - "Runtime/**"
  - "Tests/Runtime.Tests/**"
---

# C++（Runtime）

構成と依存の向きは [docs/project-structure.md](../project-structure.md)。

- 依存は `Core <- RHI <- RenderGraph <- RenderPipeline`、`Core <- Asset <- Scene`、`RenderPipeline -> Asset`。上向きの参照を作らない。**RenderPipeline は Scene を参照しない**（Runtime.exe がつなぐ）。
- include は `Runtime/` からの相対で書く（`#include "Core/Core.h"`）。外部ライブラリは `<>`。
- 各ライブラリは `pch.h`（プリコンパイルヘッダ）を持つ。`.cpp` の先頭で `#include "pch.h"`。
- `d3d12.h` を include するヘッダは RHI の内側に閉じ込める。公開ヘッダは前方宣言を使う。
- 設定は `Cpp.Common.props`。C++20、`/W4`、`/utf-8`。ライブラリを足したら `SDEngine.slnx` に追加する。
- 命名、エラー処理、整形などのコーディング規約は [coding-style.md](coding-style.md)。
