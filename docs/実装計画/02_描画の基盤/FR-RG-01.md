# FR-RG-01 Render Graph のパス登録

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、決定記録（D-ENG-19、D-ENG-29、D-ENG-30、D-ENG-37、D-ENG-42、D-ENG-54、D-TST-09）、規約から作った。FR-RHI-03、FR-RHI-04 の上に作る。画像テストは、01 で作ったヘッドレス実行と画像比較 CLI（FR-TST-01）で判定する。RenderGraph のライブラリは RenderHardwareInterface だけを参照する（[cpp-runtime](../../rules/cpp-runtime.md)）。FR-RG-02〜05 は、ここで作る登録の形の上に足す。

### 受け入れ条件（仕様書のまま）

1. 3 パス構成の画像テストが一致する。

画像テストは、D-TST-04 の画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で判定し、比較先は承認前は「候補」（U-03-4）。あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

Unity 6 の RenderGraph と同じく、「登録 → コンパイル → 実行」の 3 段階にする（D-RG-01）。名前空間は `SDEngine::RenderGraph`（D-CNV-08）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp` | `SDEngine::RenderGraph::RenderGraph` | デバイスを持たない（既定のコンストラクタで作る）。`AddPass(std::string_view name, setup, execute)` でパスを登録する（D-RG-01）。`setup` は登録のときにすぐ呼び、`execute` はとっておいて実行のときに呼ぶ。`ImportTexture(std::string_view name, const ImportedTextureDesc&)` でグラフの外のテクスチャ（出力先）を記述子（幅、高さ、形式）だけで宣言し、`TextureHandle` を返す。実物は、実行の前に `SetImportedTexture(handle, RenderHardwareInterface::Texture&)` で結ぶ。`Compile()` は CPU だけで実行の計画（`CompiledGraph`）を作り、GPU のリソースを作らない。`Execute(TransientResourcePool&, RenderHardwareInterface::CommandList&)` で、計画どおりに `execute` を呼ぶ。結んでいない取り込みや、記述子と大きさ・形式が違う実物は、プログラムのバグとして `SDEngine::Check` で止める。`Reset()` で次のフレームのために空にする（中のコンテナは `clear()` で使い回す。D-ENG-37） |
| RenderGraph | `RenderGraph/TransientResourcePool.h/.cpp` | `SDEngine::RenderGraph::TransientResourcePool` | GPU の側。`Create(RenderHardwareInterface::Device&, RenderHardwareInterface::DescriptorHeap&)`。`Execute()` の中で `CompiledGraph` の `Create` したリソース（トランジェント）の一覧を受け取り、テクスチャと SRV（FR-RHI-04 の `DescriptorIndex`）を用意する。この要件ではコミットされたリソースで作り、FR-RG-04 でヒープの中の Placed Resource に替える。グラフの構成（リソースの記述子の並び）が前のフレームと同じなら作り直さない（D-ENG-37）。捨てるリソースは、使っていたフレームの GPU の完了のあとに解放する |
| RenderGraph | `RenderGraph/RenderGraph.h` | `AddPass` の条件と、パスの枠 | `requires std::invocable<Setup&, RenderGraphBuilder&> && std::invocable<Execute&, RenderGraphContext&>`（D-ENG-29）。パスの名前は `std::string_view` で受け、フレームをまたいで使い回すパスの枠の `std::string` に `assign` する（前のフレームの容量を使うので確保しない。D-ENG-30 の例外で、理由をコメントに書く。D-ENG-54） |
| RenderGraph | `RenderGraph/PassFunction.h` | `SDEngine::RenderGraph::Detail::PassFunction<Capacity>` | `execute` をしまう自前の関数の型（D-ENG-54）。キャプチャの大きさに上限（`Capacity`。最初は 64 バイト）を持つ固定の領域に置き、ヒープを確保しない（D-ENG-37）。上限を超えたら `static_assert` で止める。ムーブだけできる。標準の `std::move_only_function` を使わない理由（確保しうる。D-ENG-19）をコメントに書く |
| RenderGraph | `RenderGraph/RenderGraphBuilder.h/.cpp` | `SDEngine::RenderGraph::RenderGraphBuilder` | `setup` に渡す。`Create(std::string_view name, const TextureDesc&)` は新しいリソースの `TextureHandle` を返す。リソースの名前は、パスの名前と同じく、使い回すリソースの枠の `std::string` に `assign` する（D-ENG-69。Render Graph 情報のデバッガ連携 FR-RG-06 のスナップショットが使う）。`Read(handle)`、`Write(handle)` で、そのパスの読み書きを宣言する。`AllowPassCulling(false)` で、そのパスをカリングしない印を付ける（読み戻しのように出力を持たないパスのため。Unity と同じ名前） |
| RenderGraph | `RenderGraph/RenderGraphResources.h` | `SDEngine::RenderGraph::TextureHandle`、`TextureDesc`、`ImportedTextureDesc` | ハンドルはグラフの中のリソースの番号（`uint32_t`）。`TextureDesc` は幅、高さ、形式、クリアの値。`ImportedTextureDesc` は幅、高さ、形式（最初と最後の状態は FR-RG-02 で足す） |
| RenderGraph | `RenderGraph/RenderGraphContext.h/.cpp` | `SDEngine::RenderGraph::RenderGraphContext` | `execute` に渡す。`GetCommandList()`、`GetTexture(handle)`（`RenderHardwareInterface::Texture&`。トランジェントは `TransientResourcePool`、取り込んだものは `SetImportedTexture` で結んだ実物）、`GetSrvIndex(handle)` |
| RenderGraph | `RenderGraph/RenderGraph.cpp` | `Compile()` の最初の形 | このまとまりの最初は、登録した順を実行の一覧にする（CPU だけ）。`Execute()` が `TransientResourcePool` に `Create` したリソースを用意させてから `execute` を呼ぶ。バリアは各パスの `execute` の中で `CommandList::Transition()`（FR-RHI-01）を呼んで出す。実行順とバリアの自動決定は FR-RG-02、カリングは FR-RG-03、メモリの共有は FR-RG-04 で足す |
| RenderGraph | — | 取り込んだリソースとカリングの根 | `ImportTexture` で取り込んだリソースに書くパスと、`AllowPassCulling(false)` のパスを、カリング（FR-RG-03）の根にする。取り込みの最初と最後の状態（`RenderHardwareInterface::ResourceState`）の引数は、状態の型を作る FR-RG-02 で足す |
| Runtime.exe | `Runtime/Runtime/TestScenes.cpp`（足す） | `test_render_graph` | FR-TST-01 のテストシーンの表に、下の 3 パス（描く → 反転 → 出力へ写す）を足す（D-TST-09）。出力先は `ImportTexture` で宣言し、ヘッドレスの描画先を `SetImportedTexture` で結ぶ |
| テスト | `Tests/Runtime.Tests/RenderGraph/` | `RenderGraphRegistrationTests`、`PassFunctionTests`、`ThreePassTests` | 下のテストコード |

- 登録とコンパイル（`AddPass`、`ImportTexture`、`Compile()`）はデバイス無しで動く。GPU を使わないテスト（この要件の登録、FR-RG-02 の実行順とバリア、FR-RG-03 のカリング、FR-RG-04 の寿命と割り当て）は、`RenderGraph graph;` だけで組む。GPU のリソースを作るのは `TransientResourcePool` と `Execute()` だけにする。
- RenderGraph の組み立てと実行は毎フレーム通る処理なので、定常状態でヒープを確保しない（D-ENG-37）。パスとリソースの表はメンバの `std::vector` に持ち、`clear()` で使い回す。
- 毎フレーム新しい `std::move_only_function` を作らない（D-ENG-37）。`execute` は `PassFunction` にしまう（D-ENG-54）。
- RenderGraph のパスは ECS を直接見ない（FR-ECS-04。[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §3.2）。

### 手順

1. RenderGraph.vcxproj のスタブ（`LibraryName()`）を置き換え、`RenderGraph`、`RenderGraphBuilder`、`TextureHandle` の空のスタブを作る。テストの exe の参照に RenderGraph を足す（FR-TST-02）。
2. `PassFunction` のテスト（下の 1、GPU を使わない）を書いて失敗を確かめてから作る。
3. 登録のテスト（下の 1、GPU を使わない）を書いて失敗を確かめてから、`AddPass` と `Read`、`Write`、`Create`、`ImportTexture`、`AllowPassCulling` の記録を作る。
4. `Compile()` の最初の形（CPU だけ）と、`TransientResourcePool`、`SetImportedTexture`、`Execute()`、`RenderGraphContext` を作る。
5. 3 パスのテスト（下の 2）を通す。
6. [40_検証](../../仕様書/品質/40_検証.md) のテストシーンの表に `test_render_graph` があることを確かめてから、`TestScenes.cpp` に `test_render_graph` を足す。候補は、`Runtime.exe --scene test_render_graph --frames 1 --compare Tests/Images/test_render_graph.png --gpu-validation --debug-layer` を 1 回実行して作る（候補が無いので、描いた画像を候補として書き、マニフェストに `approved: false` の行を足して、終了コード 4 で終わる。FR-TST-01）。マニフェストは手で書かない。`RunTests.bat` の L2 は `Tests/Images/*.png` だけを回すので、候補ができた次の実行から、比較と決定性の検査（NFR-03）の対象になる。もう 1 回 `RunTests.bat` を回し、`[PASS] L2 image test_render_graph` を確かめる。
7. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderGraph/RenderGraphRegistrationTests.cpp（GPU を使わない）
TEST_CASE("AddPass calls setup immediately and records the declared reads, writes and creates")
{
    using SDEngine::RenderGraph::RenderGraphBuilder;
    using SDEngine::RenderGraph::RenderGraphContext;
    SDEngine::RenderGraph::RenderGraph graph;  // デバイスを使わない
    SDEngine::RenderGraph::TextureHandle color;
    uint32_t setup_calls = 0;
    graph.AddPass("A", [&](RenderGraphBuilder& builder) {
        ++setup_calls;
        color = builder.Create("Color", {.width = 64, .height = 64, .format = SDEngine::RenderHardwareInterface::Format::Rgba8Unorm});
        builder.Write(color);
    }, [](RenderGraphContext&) {});
    graph.AddPass("B", [&](RenderGraphBuilder& builder) { builder.Read(color); }, [](RenderGraphContext&) {});

    CHECK(setup_calls == 1);
    CHECK(graph.GetPassCount() == 2);
    CHECK(graph.GetPass(1).reads.front() == color);
    CHECK(graph.GetPass(0).name == "A");
}

TEST_CASE("pass names reuse the previous frame's capacity")  // D-ENG-54
{
    // 同じ名前の 2 パスを登録して Reset() し、もう 1 回同じ形で登録する。2 回目の登録のあいだ、
    // テストだけの確保の数え上げ（operator new の差し替え）が 0 のまま
}

TEST_CASE("an imported texture written by a pass is recorded as a root")
{
    // RenderGraph graph; に ImportTexture("Output", {.width = 64, .height = 64, .format = Rgba8Unorm}) で出力を宣言する
    // （実物の Texture は要らない）。それに Write するパスと、AllowPassCulling(false) のパスが、根の印を持つ。
    // Compile() もデバイス無しで通る
}

// RenderGraph/PassFunctionTests.cpp（GPU を使わない。D-ENG-54）
TEST_CASE("PassFunction stores a lambda without allocating and calls it")
{
    // 3 つの値をキャプチャしたラムダを PassFunction<64> にしまい、呼ぶと値が届く。しまうあいだの確保の数が 0。
    // 64 バイトを超えるキャプチャがコンパイルエラーになることは、static_assert のメッセージをコメントに残す（ビルドを壊すテストは置かない）
}

// RenderGraph/ThreePassTests.cpp（GPU。受け入れ条件 1 の構成を、読み戻した値でも確かめる）
TEST_CASE("three passes: draw, invert, copy to output")
{
    // パス 1: A を Create し、クリアして FR-RHI-02 の三角形を描く
    // パス 2: A を Read し、B を Create して Write。B = 1 - A を画面いっぱいの三角形で描く
    // パス 3: B を Read し、ImportTexture で宣言した出力先に写す
    // 出力先の Texture を SetImportedTexture で結び、TransientResourcePool::Create(**device, *heap) のプールで Execute する
    // 読み戻した出力が、三角形だけを描いた画像の 1 - 値と一致する（決定的なので完全一致）
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- 確保の数え上げは、テストの exe だけで `operator new` を差し替えて数える（NFR-11 の `--count-allocations` と同じ考え方。テストの共通部品に置く）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 3 パス構成の画像テスト | 手順 6 で候補を作ったあと、`test_render_graph` を `RunTests.bat` の L2 で、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（GPU-Based Validation を有効にする） | `Build/test-results.txt` の `[PASS] L2 image test_render_graph` と決定性の行、`Tests/Images/manifest.json` の候補の行（CLI が書いたもの） |
| 登録の記録、名前の確保 0、根の印 | `RenderGraphRegistrationTests` | doctest の結果（`Build/test-log.txt`） |
| `execute` のしまい方（D-ENG-54） | `PassFunctionTests` | doctest の結果 |
| 3 パスの結果（読み戻し） | `ThreePassTests` | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- `setup` のラムダが参照でキャプチャしたローカル変数を、`execute` が実行のときに使えるか（`setup` は登録のときに終わるので、`execute` に渡す値はパスのデータとしてグラフに持たせる必要があるか）。
- `PassFunction` の上限 64 バイトで、このまとまりと 06 以降のパスのキャプチャが収まるか。足りなければ上限を上げ、理由をコメントに書く。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `execute` は、キャプチャの大きさに上限がある自前の関数の型（`PassFunction`）にしまい、ヒープを確保しない。上限を超えたら `static_assert` で止め、自前の型を作る理由をコメントに書く（D-ENG-54）。
- パスの名前は `std::string_view` で受け、フレームをまたいで使い回す `std::string` に代入する。D-ENG-30 の例外で、理由をコメントに書く（D-ENG-54）。
- 最終出力は `ImportTexture` で取り込み、取り込んだリソースに書くパスをカリングの根にする。出力を持たないパスのために `AllowPassCulling(false)` を足す。最初と最後の状態の引数は FR-RG-02 で足す。
- 3 パス構成は「描く → 反転 → 出力へ写す」。テストシーンの名前は `test_render_graph`。新しいテストシーンなので、[40_検証](../../仕様書/品質/40_検証.md) のテストシーンの表に先に足す（D-TST-05。仕様を変えるときは先に仕様書を書き換える）。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-15）

- 登録とコンパイルは CPU だけで動かし、`RenderGraph` はデバイスを持たない。取り込むリソースは `ImportTexture(name, ImportedTextureDesc)` で記述子だけで宣言してハンドルを返し、実物の `Texture&` は実行の前に `SetImportedTexture` で結ぶ。GPU のリソース（トランジェントと SRV）は、デバイスを持つ `TransientResourcePool` が `Execute()` の中で用意する。`RenderHardwareInterface::Texture` は `Device&` を取る関数でしか作れないので、GPU を使わないテスト（この要件、FR-RG-02〜04、FR-RG-06 の受け入れ条件 1）をデバイス無しで書けるようにするため。
- リソースの名前も、パスの名前と同じく `std::string_view` で受け、使い回す枠の `std::string` に `assign` する（D-ENG-69。D-ENG-54 をリソースの名前に広げる）。
- 新しいテストシーンの候補は、`Runtime.exe --scene <名前> --frames 1 --compare Tests/Images/<名前>.png --gpu-validation --debug-layer` を 1 回実行して作る（FR-TST-01 の「候補が無い」の動き。マニフェストの行は CLI が書く）。`RunTests.bat` の L2 は、できた PNG を次の実行から回す。
