---
paths:
  - "Runtime/**"
  - "Tests/Runtime.Tests/**"
---

# C++ のコーディング規約

ベースは [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html) と [ClickHouse の C++ スタイル](https://clickhouse.com/docs/ja/resources/develop-contribute/contribute/style)。両方に共通する点は、従う。食い違う点は、下の表で決めた。表にないことは Google C++ Style Guide に従う。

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
| 名前空間 | `PascalCase`。最上位は `SDEngine`、その下はライブラリ名（D-CNV-08）。Core の部品は `SDEngine` の直下に置く（D-ENG-45） | `SDEngine::RenderGraph`、`SDEngine::Result` |
| ファイル | 中身の型と同じ名前の `PascalCase.cpp` / `.h` | `RenderGraph.h` |
| 略語 | 変数では小文字、型と関数では大文字のまま | `mysql_connection`、`MySQLConnection` |

- メンバは**必ず `this->` を付けて参照する**。引数やローカルをメンバと同名にしない。隠蔽の警告 C4458 が出たら直す。
- 名前は英語。広く知られた略語（`SRV`、`PSO`、`RTV`）は、型、関数、変数の名前で使ってよい。**ライブラリ（モジュール）の名前と、それに合わせた名前空間とフォルダは略さない**（`RenderHardwareInterface`。`RHI` としない。D-CNV-10）。
- **Win32 のヘッダがマクロで定義している名前の関数、メンバ、型は作らない**（`Yield`、`SendMessage`、`PostMessage`、`GetMessage`、`CreateWindow`、`LoadImage`、`GetObject`、`DrawText` など。D-ENG-39）。`windows.h` は、全ライブラリの PCH に入っている。そのため、その名前はマクロに置き換わり、コンパイルできなくなる。ぶつかったら、名前を変える。`#undef` で消さない。

## 書き方

- ヘッダは `.h`。ガードは `#pragma once`。include ガードは書かない。`.cpp` の先頭は `#include "pch.h"`（[cpp-runtime.md](cpp-runtime.md)）。
- `using namespace` は書かない。
- **呼び出し側がすぐ対処する、起こりうる失敗は `SDEngine::Result<T, E = HRESULT>` で返す**（`Core/Result.h`。D-ENG-20、D-ENG-33）。呼び出し側は必ず確認する。
  - `SDEngine::Result` は標準の `std::expected<T, E>` の別名。失敗は `return std::unexpected(hr);` で返す。確認し忘れは `[[nodiscard]]` の警告（C4834）で分かる。
  - 値を返さないものは `Result<void>`。`bool` と出力引数で返さない。
  - 失敗の理由は既定で `HRESULT`。詳しい理由が要るものだけ、専用の型を `E` に使う。詳しい理由が要るものは、シェーダのコンパイル、`.meta` の読み込みなど。
  - 「見つからない」が正常な結果である検索は `std::optional<T>` で返す。
- **深いところで続けられなくなり、その処理をまるごとやめる失敗は、例外を投げてよい**（D-ENG-24）。標準ライブラリが投げる例外もそのまま使ってよい。
  - 例外は、次の境目で必ず捕まえる。境目は、アセットの読み込みの入口、エディタからのコマンドを処理する所、各スレッドの一番外側。`WndProc` と C や COM のコールバック、非同期のタスクも境目。捕まえた例外は、ログを書いて報告する。握りつぶさない。
  - 毎フレームのループの中では投げない。
  - `std::bad_alloc` は境目でも捕まえない。`std::set_terminate()` で登録した処理が、例外の内容をログに書いてから終える。
  - **境目の書き方は次の形だけにする**（D-ENG-41）。`std::exception` かどうかの区別は `DescribeException` が行う。コルーチンの `unhandled_exception()` も、`std::bad_alloc` は保存せずに投げ直す。

    ```cpp
    catch (const std::bad_alloc&)
    {
        throw;
    }
    catch (...)
    {
        // ログを書いて報告する（握りつぶさない）
        ... SDEngine::DescribeException(std::current_exception()) ...
    }
    ```
  - rapidyaml の例外は、`.meta` を読む関数の中で捕まえて `Result` に変える（D-ENG-14）。
- **アサートは `SDEngine::Check` と `SDEngine::Assert`**（`Core/Assert.h`。D-ENG-22）。アサートは、プログラムのバグを見つけるために使う。起こりうる失敗には使わない。起こりうる失敗は、`Result` で返す。
  - `SDEngine::Check(condition, message)` は Release でも確かめる。初期化や、破れたまま進むとデータが壊れる所など、軽くて大事なチェックに使う。
  - `SDEngine::Assert(condition, message)` は Debug だけで確かめる。重いチェック（ループで全要素を調べるなど）は、`if constexpr (SDEngine::IS_DEBUG)` で囲む。囲んだチェックは、Release では評価しない。
  - メッセージは、固定の文字列にする。条件の式は、ログに残らない。そのため、メッセージには、何が破れたかを書く。
  - 失敗したら、場所とメッセージに加えて、`std::stacktrace` の呼び出し履歴もログに書く（D-ENG-34）。`std::set_terminate()` の処理も同じ。メモリ不足でも書けるよう、確保しない固定の文を先に書く。呼び出し履歴などは、取れたら足す。終えるときは、ダイアログを出さない（D-ENG-48。`Core/FatalError.h` がまとめて行う）。
  - 標準の `assert` とアサート用のマクロは使わない。コンパイル時に分かることは `static_assert` で確かめる。
- **STL のコンテナを積極的に使う**（`std::vector`、`std::unordered_map` など。D-ENG-19）。自前のコンテナは、STL で足りない理由があるときだけ作る。作るときは、理由をコメントに残す。
  - メモリ確保の失敗（`std::bad_alloc`）は、回復できないものとして捕まえない（プロセスを終える）。exe の `main` の最初で、`SDEngine::InstallOutOfMemoryHandler()` を呼ぶ。これで、確保に失敗したその場所で、ログ（呼び出し履歴を含む）を書いて終える（D-ENG-49）。その場所で書くのは、`bad_alloc` を投げ直すと、確保の場所が履歴から消えるため。
- **文字列は UTF-8 の `std::string` で持つ**（D-ENG-21）。exe は、UTF-8 モードのマニフェストで動かす。`UNICODE` は定義しない。Win32 は、A 版に UTF-8 をそのまま渡す。
  - UTF-16 しか受けない API を呼ぶ所でだけ、`Core` の `ToWide()` / `ToUtf8()` で変換する。UTF-16 しか受けない API は、DX12 の `SetName`、DXGI、DXC、DirectXTex など。`std::wstring` を持ち回らない。
  - `u8"..."` のリテラルは使わない。C++20 以降は、このリテラルが `char8_t` になる。`char8_t` は、`std::string` に入らない。`/utf-8` を指定しているので、ふつうの `"..."` が UTF-8 になる。
  - **ウィンドウだけは W 版で作る**（D-ENG-43）。使う W 版は、`RegisterClassExW`、`CreateWindowExW`、`DefWindowProcW`、メッセージの取得と送り出しの W 版。W 版には、文字列を `ToWide()` で渡す。A 版のウィンドウでは、`WM_CHAR` が ANSI になる。そのため、日本語の入力が壊れる。
  - exe の `main` の最初で、`SetConsoleOutputCP(CP_UTF8)` を呼ぶ。正常に終わるときに、元の値へ戻す。理由は、次のとおり。UTF-8 モードでも、コンソールの出力のコードページは変わらない。コンソールは、起動した cmd と共有している（D-ENG-43、D-ENG-50）。
- **整数は、すべて幅を決めた型**（`int32_t`、`uint32_t`、`uint64_t` など。D-ENG-26）。`int` や `size_t` の変数は持たない。
  - `size()` や `sizeof` が返す `size_t` は、受け取るときに `static_cast` で変換する。要素を先頭から順に扱うだけなら、範囲 for を使う。添字は持たない。
  - 要素数と添字は `uint32_t`、バイト数とオフセットは `uint64_t`（D-ENG-47）。
  - Win32 と D3D12 の API の境目では、API の型をそのまま使ってよい（D-ENG-47）。境目は、構造体のメンバ、API の引数と戻り値、`main` とコールバックの引数。API の型は、`UINT`、`DWORD`、`BOOL`、`HRESULT`、`WPARAM`、`int` など。自分の変数にするときは、幅を決めた型にする。
- RTTI（`dynamic_cast`、`typeid`）は使ってよい（D-ENG-25）。
- **スレッドと同期は標準ライブラリ**（`std::jthread`、`std::mutex`、`std::atomic`、`std::condition_variable`。D-ENG-27）。Win32 は、標準に無いことだけに使う。標準に無いことは、GPU のフェンスを待つイベント、`SetThreadDescription`、優先度。
  - **スレッドは `SDEngine::StartThread(name, function)`（`Core/Thread.h`）だけで作る**（D-ENG-38）。`std::jthread` や `std::thread` を直接作らない。MSVC では、`std::set_terminate()` の処理がスレッドごと。そのため、`StartThread` は、新しいスレッドで `std::set_terminate()` の処理を登録する。`StartThread` は、スレッド名も付ける。`StartThread` は、一番外側で例外を捕まえて、ログに書く。
- **非同期処理は `SDEngine::Task` と `co_await` で書く**（D-ENG-28）。使い心地は、UniTask に合わせる。仕様は、[03_非同期処理](../../work/仕様書/基盤/03_非同期処理.md) にある。
  - `co_await` のあとは元のスレッドに戻らない。ECS と RenderHardwareInterface に触る前に `co_await SDEngine::Async::SwitchToMainThread()` を書く。
  - 待たずに実行するときは、`TaskVoid` を返す。このときは、`.Forget()` を呼ぶ。`Task` を捨てない。`Task` は `[[nodiscard]]` なので、捨てると警告になる（D-ENG-55）。
  - 待つ関数（`WaitForTiming`、`NextFrame`、`DelayFrame` など）は `Task` ではなく、ヒープを確保しない待ち受けの型を返す（D-ENG-55、D-ENG-37）。
  - `SDEngine::SyncWait` はテストと起動時だけ。メインループの中では使わない。
- **テンプレートの条件は concepts の `requires` 節で書く**（D-ENG-29）。`std::enable_if` は使わない。
  - 公開ヘッダのテンプレートには必ず条件を付ける。`.cpp` の中だけで使うものは任意。
  - 書き方は `requires` 節だけにする。`template <std::integral T>` と、`auto` で受ける省略形（`void F(std::integral auto value)`）は使わない。`requires` の行は `.clang-format` が独立させる。
  - 自分で作る concept は PascalCase（`Awaitable`、`Component`）。標準にある concept（`std::integral`、`std::invocable`、`std::predicate` など）は作り直さない。
- **文字列と並びの受け渡しは、次の書き方だけにする**（D-ENG-30）。

  | 場面 | 書き方 | 使わない書き方 |
  |---|---|---|
  | 引数: 文字列を読むだけ | `std::string_view name` | `const std::string&`、`const char*`、`const std::string_view&` |
  | 引数: 並びを読むだけ | `std::span<const T> items` | `const std::vector<T>&`、ポインタと要素数の 2 引数、`const std::span<T>` |
  | 引数: 呼び出し側が用意したメモリに書く | `std::span<T> out` | `T*` と要素数、`std::vector<T>&` |
  | 引数: 受け取って中に持つ | `std::string` / `std::vector<T>` を値で受ける。`std::move` で入れる | `string_view` で受けてコピーする |
  | 戻り値: 自分のメンバを見せる | `std::string_view` / `std::span<const T>` | `const std::string&`、`const std::vector<T>&` |
  | 戻り値: 新しく作ったもの | `std::string` / `std::vector<T>` | `string_view`、`span`、出力引数 |

  - `string_view` と `span` は、値で渡す。`string_view` と `span` は、メンバ変数にしない。見せた `string_view` / `span` が使えるのは、そのオブジェクトが生きていて中身を変えないあいだだけ。
  - `std::span<T, N>` は使わない。渡すときは、コンテナをそのまま渡す。`std::span(...)` と書くのは、`subspan` などで切り出すときだけ。
  - **コルーチン（`Task`、`TaskVoid` を返す関数）は例外**: 引数は、持ち主になる型（`std::string`、`std::vector<T>`）を値で受ける。`string_view`、`span`、参照では受けない。`Task<T>` の `T` にも使わない。指す先のデータが、コルーチンの再開より先に消えることがあるため。
  - `\0` で終わる文字列しか受けない API（Win32 の A 版、C の関数）には、`std::string(name).c_str()` で渡す。先頭と末尾で受ける関数がある API（ImGui の `TextUnformatted` など）は、そちらを使う。このときは、`std::string` を作らない。
  - 毎フレーム通る処理では、一時的な `std::string` を作らない。準備のときに作ってメンバに持った `std::string` の `c_str()` を渡す。または、`"%.*s"` の書式で長さと先頭を渡す（PIX のマーカー、`ImGui::Text`。D-ENG-42）。
  - **毎フレーム組み立てる Render Graph のパスの登録（FR-RG-01）は例外**（D-ENG-54）。パスの名前は、`std::string_view` で受ける。受けた名前は、フレームをまたいで使い回す `std::string` に代入する。これは、表の「受け取って中に持つ」の例外。理由は、コメントに書く。execute は、キャプチャの大きさに上限がある自前の関数の型にしまう。ヒープは確保しない（D-ENG-37）。
  - 文字列をキーにする `std::unordered_map` は `std::unordered_map<std::string, T, SDEngine::StringHash, std::equal_to<>>` と書く。検索は、`string_view` のまま行う。`SDEngine::StringHash` は、`Core` の透過的ハッシュ。
  - 「無い」を `nullptr` で表さない。空で足りるなら、空の `string_view` / `span` にする。空と無いを区別するときは、`std::optional` で包む。
- **アルゴリズムは ranges 版を使う**（`std::ranges::sort(items)`、`std::ranges::find(items, target)`。D-ENG-31）。先頭と末尾を渡す版は、ranges 版が無いもの（`std::accumulate`、`std::reduce`、`std::iota` など `<numeric>` の関数）だけに使う。
  - メンバの値で比べたり探したりするときは射影を使う（`std::ranges::sort(lights, {}, &Light::intensity)`）。比べ方そのものを変えるときだけ、比べる関数を書く。
  - views は `std::views::enumerate` と `std::ranges::to` だけ使う（D-ENG-46）。ほかの views（`std::views::filter`、`std::views::transform` など）は使わない。絞り込みは、`for` と `if` で書く。`map` は、構造化束縛（`for (const auto& [key, value] : map)`）で書く。
  - 添字が要るループは `for (const auto& [index, item] : std::views::enumerate(items))` で書く。添字は `std::ptrdiff_t` なので、保存するときは `static_cast<uint32_t>(index)` にする。
- **毎フレーム通る処理では、定常状態でヒープを確保しない**（D-ENG-37。NFR-11 のテストで確かめる）。対象は ECS のシステムの毎フレームの処理、RenderGraph の組み立てと実行、描画パス、ビューポートの ImGui。起動、読み込み、編集のときは確保してよい。
  - コンテナは、メンバに持つ。`clear()` で使い回す。最初に `reserve()` する。
  - 毎フレームの文字列は `std::format_to_n` で `std::array<char, N>` に書く。ImGui には、先頭と末尾で渡す。
  - 毎フレーム、新しい `Task` を作らない。毎フレーム、`.Forget()` しない。毎フレーム、`std::move_only_function` を作らない。
  - `std::pmr` などのフレーム用アロケータは使わない。計測で足りないと分かったら考える。
- リソースは RAII で管理する。COM は `ComPtr`、所有するヒープは `std::unique_ptr`（共有が要るときだけ `shared_ptr`）。`delete` を書かない。
- ポインタより、参照を優先する。`const` を既定にする。C スタイルのキャストは使わない（`static_cast` など）。
- 派生クラスの仮想関数には `override` を付ける。`virtual` は書かない。

## 実装とテスト

この節は、C++ だけでなく、C# と HLSL にも当てはめる（D-PH-68）。

- **実装はテストを知らない。** テストの名前、テスト用のシーンの名前、期待値で分岐しない。期待値と同じ定数を実装に直書きしない。
- **テスト用の入口は、明示のフラグでだけ有効にする。テスト用の入口は、本番の経路のできるだけ手前から入れる。** 省く範囲があれば、その入口のコメントに書く。
- **テストのためだけに公開の API の形を変えない。** 差し替え口（インターフェイス、時刻の引数）と、読むだけの数え上げは使ってよい。

## 整形

- 整形は `.clang-format` に任せる。手で整形を直さない。
- インデントは 4 スペース、行は 120 文字まで、波括弧は独立行（C# と同じ見た目）。名前空間の中もインデントする。閉じ括弧にコメントは付けない。

## コメント

**コメントには「なぜ」（WHY）だけを書く。「何をするか」（WHAT）は、名前とコードで表す**（D-ENG-58、D-ENG-75、D-ENG-76）。無駄なコメントは書かない。

この節は、C++ だけでなく、C#、HLSL、PowerShell のコメントにも当てはめる。

- 日本語で書く。
- **書くもの**は、コードを読んでも分からないことだけ。次のものを書く:
  - なぜこの書き方なのか。ほかの素直な書き方を採らなかった理由。例は「最適なクリア値は渡さない。違う色でクリアすると Debug Layer が警告を出すため」。
  - コードを使う人が守らないと壊れる前提や制約（呼ぶ順番、スレッド、寿命、GPU が終わるまで触らないこと）。実装計画に同じ内容があっても、コメントに書く。
  - 公開ヘッダの宣言では、名前と型から分からない約束（失敗のとき何を返すか、所有、事前条件）。公開ヘッダの宣言では、エンジンを使う人に伝える必要のある説明（使い方、守ること）。
- **書かないもの**:
  - 決定と要件の ID（`D-`、`FR-`、`NFR-`）。要件への参照としても書かない。
  - 実装計画の説明の転載と、実装計画への参照。
  - 仕様書へのパスと、外部の資料の URL。要る内容は、コメントに文章で書く。
  - 実装計画を立てるときに決めたこと（「〜と決めた」「決定に従う」）。決めた経緯は、決定記録と実装計画に残す。コメントには、コードを読む人と使う人に要ることだけを書く。
  - コードの言い換え（`// デバイスを作る`、`// 幅を返す`、`// ループで回す`）。
  - 名前を読めば分かる関数やメンバの説明（`GetWidth()` に「幅を返す」）。
  - 処理の区切りの見出し（`// 初期化`、`// 後片付け`）。区切りが要るほど長いなら、関数に分ける。
  - 変更の履歴（「以前は〜だった」「〜に直した」）。履歴は git に残す。
  - 閉じ括弧のコメント、コメントアウトしたコード、作業の印（TODO など）。残す作業は、実装計画に書く。
- 「なぜ」のコメントは 1〜2 行で書く。エンジンを使う人に伝える必要のある説明は、長くなっても書く。
- コードを変えたら、合わなくなったコメントを同じ変更で直すか消す。
- **テストケースの名前、ログとアサートのメッセージにも ID を書かない。** ID だけでは、実装計画を見ないと分からない。そのため、何を確かめるか、何が起きたかを文章で書く。
- 既存のコードに残っている ID は、そのコードをリファクタリングするときに直す。

| 書かない（WHAT） | 書く（WHY） |
|---|---|
| `// コマンドリストを閉じる` | `// 作った直後は記録中なので、閉じて Begin から使う形にそろえる。` |
| `// ウィンドウクラスを登録する` | `// ウィンドウクラスはプロセスで 1 回だけ登録する（2 回目は失敗するため）。` |
| `// カウンタを増やす` | `// コールバックはどのスレッドから呼ばれるか決まっていないので atomic にする。` |
