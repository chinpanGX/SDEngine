---
paths:
  - "Runtime/**"
  - "Tests/Runtime.Tests/**"
---

# C++ のコーディング規約

ベースは [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html) と [ClickHouse の C++ スタイル](https://clickhouse.com/docs/ja/resources/develop-contribute/contribute/style)。両方に共通する点は従い、食い違う点は下の表で決めた。表にないことは Google C++ Style Guide に従う。

C#（Editor）は `.editorconfig` に従う（[csharp-editor.md](csharp-editor.md)）。

## 命名

| 対象 | 規則 | 例 |
|---|---|---|
| 型（class / struct / enum / using） | `PascalCase`。インターフェイスは `I` 始まり | `RenderGraph`、`IRenderPass` |
| 関数・メソッド | `PascalCase` | `CreateBuffer()` |
| 変数・引数 | `snake_case` | `buffer_size` |
| メンバ変数 | `snake_case`。接頭辞も末尾記号も付けない | `buffer_size` |
| 定数・マクロ | `ALL_CAPS` | `MAX_FRAME_COUNT` |
| enum | `enum class`。値は `PascalCase` | `Format::Rgba8` |
| 名前空間 | `PascalCase`。最上位は `SD`、その下はライブラリ名 | `SD::RenderGraph` |
| ファイル | 中身の型と同じ名前の `PascalCase.cpp` / `.h` | `RenderGraph.h` |
| 略語 | 変数では小文字、型と関数では大文字のまま | `mysql_connection`、`MySQLConnection` |

- メンバは**必ず `this->` を付けて参照する**。引数やローカルをメンバと同名にしない。隠蔽の警告 C4458 が出たら直す。
- 名前は英語。広く知られた略語（`RHI`、`SRV`、`PSO`）は使ってよい。

## 書き方

- ヘッダは `.h`。ガードは `#pragma once`（include ガードは書かない）。`.cpp` の先頭は `#include "pch.h"`（[cpp-runtime.md](cpp-runtime.md)）。
- `using namespace` は書かない。
- **例外は使わない**。失敗は `HRESULT` か戻り値で返し、呼び出し側が必ず確認する。DX12 の API に合わせる。
  - 例外でしかエラーを受けられない外部ライブラリ（rapidyaml。D-ENG-14）は、そのライブラリを呼ぶ関数の中だけで `try` / `catch` し、戻り値に変えて返す。例外を関数の外へ出さない。自分のコードでは `throw` を書かない。
- リソースは RAII で管理する。COM は `ComPtr`、所有するヒープは `std::unique_ptr`（共有が要るときだけ `shared_ptr`）。`delete` を書かない。
- 参照を優先し、`const` を既定にする。C スタイルのキャストは使わない（`static_cast` など）。
- 派生クラスの仮想関数には `override` を付け、`virtual` は書かない。

## 整形

- 整形は `.clang-format` に任せる。手で整形を直さない。
- インデントは 4 スペース、行は 120 文字まで、波括弧は独立行（C# と同じ見た目）。名前空間の中もインデントする。閉じ括弧にコメントは付けない。

## コメント

- 日本語で書く。**何をするかではなく、なぜそうするかを書く**。名前とコードで分かることは書かない。
- 自明でないコードには、理由か前提をコメントで残す。
- コメントアウトしたコードは残さない。
