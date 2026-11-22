# FR-RG-01 Render Graph のパス登録

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、決定記録（D-ENG-29、D-ENG-30、D-ENG-37、D-ENG-42）、規約から作った。FR-RHI-03、FR-RHI-04 の上に作る。RenderGraph のライブラリは RHI だけを参照する（[cpp-runtime](../../rules/cpp-runtime.md)）。FR-RG-02〜05 は、ここで作る登録の形の上に足す。

### 受け入れ条件（仕様書のまま）

1. 3 パス構成の画像テストが一致する。

画像テストは、D-TST-04 の画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で判定し、比較先は承認前は「候補」（U-03-4）。あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

Unity 6 の RenderGraph と同じく、「登録 → コンパイル → 実行」の 3 段階にする（D-RG-01）。名前空間は `SDEngine::RenderGraph`（D-CNV-08）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraph.h/.cpp` | `SDEngine::RenderGraph::RenderGraph` | `AddPass(name, setup, execute)` でパスを登録する（D-RG-01）。`setup` は登録のときにすぐ呼び、`execute` はとっておいて実行のときに呼ぶ。`Compile()` で実行の計画を作り、`Execute(RHI::CommandList&)` で計画どおりに `execute` を呼ぶ。`Reset()` で次のフレームのために空にする（中のコンテナは `clear()` で使い回す。D-ENG-37） |
| RenderGraph | `RenderGraph/RenderGraph.h` | `AddPass` の条件 | `requires std::invocable<Setup&, RenderGraphBuilder&> && std::invocable<Execute&, RenderGraphContext&>`（D-ENG-29）。`execute` のしまい方とパスの名前の持ち方は「確認したいこと」の 1、2 |
| RenderGraph | `RenderGraph/RenderGraphBuilder.h/.cpp` | `SDEngine::RenderGraph::RenderGraphBuilder` | `setup` に渡す。`Create(TextureDesc)` は新しいリソースの `TextureHandle` を返す。`Read(handle)`、`Write(handle)` で、そのパスの読み書きを宣言する |
| RenderGraph | `RenderGraph/RenderGraphResources.h` | `SDEngine::RenderGraph::TextureHandle`、`TextureDesc` | ハンドルはグラフの中のリソースの番号（`uint32_t`）。`TextureDesc` は幅、高さ、形式、クリアの値 |
| RenderGraph | `RenderGraph/RenderGraphContext.h/.cpp` | `SDEngine::RenderGraph::RenderGraphContext` | `execute` に渡す。`GetCommandList()`、`GetTexture(handle)`（`RHI::Texture&`）、`GetSrvIndex(handle)` |
| RenderGraph | `RenderGraph/RenderGraph.cpp` | `Compile()` の最初の形 | このまとまりの最初は、登録した順に実行し、`Create` したリソースをコミットされたリソースで作る。実行順とバリアは FR-RG-02、カリングは FR-RG-03、メモリの共有は FR-RG-04 で足す |
| RenderGraph | — | グラフの外のリソース（出力先） | 最終出力をどう指すかは「確認したいこと」の 3 |
| テスト | `Tests/Runtime.Tests/RenderGraph/` | `RenderGraphRegistrationTests`、`ThreePassTests` | 下のテストコード |

- RenderGraph の組み立てと実行は毎フレーム通る処理なので、定常状態でヒープを確保しない（D-ENG-37）。パスとリソースの表はメンバの `std::vector` に持ち、`clear()` で使い回す。
- 毎フレーム新しい `std::move_only_function` を作らない（D-ENG-37）。
- RenderGraph のパスは ECS を直接見ない（FR-ECS-04。[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §3.2）。

### 手順

1. RenderGraph.vcxproj のスタブ（`LibraryName()`）を置き換え、`RenderGraph`、`RenderGraphBuilder`、`TextureHandle` の空のスタブを作る。テストの exe の参照に RenderGraph を足す（FR-TST-02）。
2. 登録のテスト（下の 1、GPU を使わない）を書いて失敗を確かめてから、`AddPass` と `Read`、`Write`、`Create` の記録を作る。
3. `Compile()` の最初の形と `Execute()`、`RenderGraphContext` を作る。
4. 3 パスのテスト（下の 2）を通す。
5. 3 パスの構成を画像テストの形にし、候補を保存して比べる（ヘッドレス実行と画像比較 CLI。FR-TST-01）。シーンの名前は「確認したいこと」の 4。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderGraph/RenderGraphRegistrationTests.cpp（GPU を使わない）
TEST_CASE("AddPass calls setup immediately and records the declared reads, writes and creates")
{
    using SDEngine::RenderGraph::RenderGraphBuilder;
    using SDEngine::RenderGraph::RenderGraphContext;
    SDEngine::RenderGraph::RenderGraph graph;
    SDEngine::RenderGraph::TextureHandle color;
    uint32_t setup_calls = 0;
    graph.AddPass("A", [&](RenderGraphBuilder& builder) {
        ++setup_calls;
        color = builder.Create({.width = 64, .height = 64, .format = SDEngine::RHI::Format::Rgba8Unorm});
        builder.Write(color);
    }, [](RenderGraphContext&) {});
    graph.AddPass("B", [&](RenderGraphBuilder& builder) { builder.Read(color); }, [](RenderGraphContext&) {});

    CHECK(setup_calls == 1);
    CHECK(graph.GetPassCount() == 2);
    CHECK(graph.GetPass(1).reads.front() == color);
}

// RenderGraph/ThreePassTests.cpp（GPU。受け入れ条件 1 の構成を、読み戻した値でも確かめる）
TEST_CASE("three passes: draw, invert, copy to output")
{
    // パス 1: A を Create し、クリアして FR-RHI-02 の三角形を描く
    // パス 2: A を Read し、B を Create して Write。B = 1 - A を画面いっぱいの三角形で描く
    // パス 3: B を Read し、出力先に写す
    // 読み戻した出力が、三角形だけを描いた画像の 1 - 値と一致する（決定的なので完全一致）
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- 3 パスの中身は、おすすめの案（「確認したいこと」の 4）で書いた。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 3 パス構成の画像テスト | 3 パスの構成をヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（GPU-Based Validation を有効にする） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| 登録の記録 | `RenderGraphRegistrationTests` | doctest の結果（`Build/test-log.txt`） |
| 3 パスの結果（読み戻し） | `ThreePassTests` | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 受け入れ条件 1 は FR-TST-01 ができるまで確かめられないので、それまでは「実装済み・未検証」のままにする（[development-rules](../../development-rules.md) §2.1）。

### 実装で確かめること

- `setup` のラムダが参照でキャプチャしたローカル変数を、`execute` が実行のときに使えるか（`setup` は登録のときに終わるので、`execute` に渡す値はパスのデータとしてグラフに持たせる必要があるか）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`execute` のしまい方（毎フレームのヒープ確保 0 との両立）。** 毎フレーム `AddPass` で組み立て直す形では、ラムダを `std::move_only_function` に入れると、キャプチャが大きいと確保が起き、D-ENG-37 の「毎フレーム `std::move_only_function` を作らない」とぶつかる（おすすめ: キャプチャの大きさに上限を持つ自前の関数の型（確保しない。上限を超えたら `static_assert` で止める）にしまう。自前の型を作る理由（D-ENG-19）をコメントに残す。別案は、グラフの構成が変わったときだけ組み立て直し、毎フレームは `Execute` だけを回す形）。
2. **パスの名前の受け取り方。** 名前は PIX のマーカー（FR-RG-05）に使うのでグラフの中に持つ。規約（D-ENG-30）は「受け取って中に持つものは `std::string` を値で受ける」とするが、毎フレームの `AddPass` で `std::string` を作ると確保が起きうる（D-ENG-37、D-ENG-42）（おすすめ: `std::string_view` で受け、使い回すパスの枠の `std::string` に `assign` する（前のフレームの容量を使うので確保しない）。D-ENG-30 の例外として、理由をコメントに残す）。
3. **最終出力の指し方。** 仕様書は `Read`、`Write`、`Create` だけを書くが、出力先（スワップチェーンのバックバッファ、読み戻し先）はグラフの外にあり、カリング（FR-RG-03）の根になる（おすすめ: Unity と同じく、外のテクスチャをグラフに取り込む `ImportTexture(RHI::Texture&, 最初の状態, 最後の状態)` を足し、取り込んだリソースに書くパスを根にする。読み戻しのように出力を持たないパスのために、カリングしない印も足す）。
4. **3 パス構成の中身と、テストシーンの名前。** 仕様書は「3 パス構成」とだけ書く（おすすめ: 上のテストコードの「描く → 反転 → 出力へ写す」。答えが読み戻しでも機械で決まるため。シーンの名前は `test_render_graph`（テストシーンの一覧 FR-TST-04 に足す））。
