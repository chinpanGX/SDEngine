# FR-RG-03 不要パスのカリング

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2、§3.1）、決定記録、規約から作った。FR-RG-01 の登録と、FR-RG-02 の依存（どのパスがどのパスの出力を読むか）の上に作る。

### 受け入れ条件（仕様書のまま）

1. 出力を使わないダミーパスが実行されないことを CPU テストで確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraphCompiler.h/.cpp`（足す） | `SDEngine::RenderGraph::Detail::CullPasses()` | 根のパス（`ImportTexture` で取り込んだリソースに書くパスと、`AllowPassCulling(false)` のパス。FR-RG-01）から、依存を逆にたどり、たどれなかったパスに「カリングされた」の印を付ける（D-RG-03）。GPU を使わない |
| RenderGraph | `RenderGraph/RenderGraph.cpp`（変える） | `Compile()`、`Execute()` | `Compile()`（CPU だけ。FR-RG-01）は、カリングされたパスを実行の一覧から外し、カリングされたパスだけが `Create` したリソースを `CompiledGraph` の「作るリソースの一覧」に入れない。`TransientResourcePool`（FR-RG-01）はその一覧のものだけを作る。`Execute()` は実行の一覧だけを回す（カリングされたパスの `execute` を呼ばない） |
| RenderGraph | `RenderGraph/RenderGraph.h`（足す） | `GetCompiledGraph()` | `Compile()` の結果（実行の一覧、パスごとのカリングの印）を見せる。テストと、Render Graph 情報のデバッガ連携（FR-RG-06）が使う |

- カリングの一覧は、毎フレーム使い回す（D-ENG-37）。

### 手順

1. `CullPasses` のテスト（下の `CullingTests`、GPU を使わない）を書き、スタブで失敗を確かめる。
2. `CullPasses` を作り、`Compile()` から呼ぶ。
3. `Execute()` を、実行の一覧だけを回す形にする。
4. FR-RG-01 の 3 パスにダミーパスを足した GPU のテスト（下の `CullingGpuTests`）を通す。
5. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderGraph/CullingTests.cpp（GPU を使わない。受け入れ条件 1）
TEST_CASE("a dummy pass whose output nobody uses is culled and not in the execution list")
{
    SDEngine::RenderGraph::RenderGraph graph;  // デバイスを使わない（FR-RG-01 の決めたこと）
    // A: X を Create して Write
    // Dummy: D を Create して Write（だれも D を読まない）
    // B: X を Read し、ImportTexture("Output", 記述子) で宣言した最終出力に Write（根）
    graph.Compile();
    const auto& compiled = graph.GetCompiledGraph();
    CHECK(compiled.IsCulled(DUMMY_PASS));
    CHECK(std::ranges::find(compiled.GetExecutionList(), DUMMY_PASS) == compiled.GetExecutionList().end());
    CHECK_FALSE(compiled.IsCulled(A_PASS));
    CHECK_FALSE(compiled.IsCulled(B_PASS));
}

TEST_CASE("a chain of passes that only feeds a culled pass is culled as a whole")
{
    // P1 → P2 → Dummy（どれも根に届かない）は 3 つともカリングされる
}

TEST_CASE("a resource created only by culled passes is not allocated")
{
    // Dummy の D が、CompiledGraph の作るリソースの一覧に入らない（デバイスを使わずに確かめる）
}

TEST_CASE("a pass marked AllowPassCulling(false) is kept even without outputs")
{
    // X を Read するだけで何も書かない読み戻しのパスに AllowPassCulling(false) を付けると、そのパスと、X を書いた A が残る
}

// RenderGraph/CullingGpuTests.cpp（GPU。execute が呼ばれないことを、実際の実行でも確かめる。
// テストのためだけに GPU 無しで Execute() を回す入口は作らない）
TEST_CASE("the execute callback of a culled pass is never called")
{
    uint32_t dummy_calls = 0;
    // FR-RG-01 の 3 パスに、dummy_calls を増やすだけのダミーパスを足して 3 フレーム回す
    CHECK(dummy_calls == 0);
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ダミーパスが実行されない（CPU テスト） | `CullingTests`（GPU を使わない）。`Compile()` の結果（`Execute()` が回す唯一の一覧）にダミーが無いことで確かめる | doctest の結果（`Build/test-log.txt`） |
| 実際の実行でも呼ばれない | `CullingGpuTests` | doctest の結果 |
| 画像が変わらないこと | FR-RG-01 の 3 パスの画像テスト（FR-TST-01） | `Build/test-results.txt` の L2 の行 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- 根が 1 つも無いグラフ（最終出力に書くパスが無い）では、全パスがカリングされる。そのときに `Execute()` が何もせずに戻り、Debug Layer の警告も出ないか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- CPU テストは、`Compile()` の結果（`Execute()` が回す唯一の一覧）にダミーが無いことで確かめ、`execute` が呼ばれないことは GPU のテスト（`CullingGpuTests`）で補う。テストのためだけに GPU 無しで `Execute()` を回す入口は作らない。
- 根は、`ImportTexture` で取り込んだリソースに書くパスと、`AllowPassCulling(false)` のパス（FR-RG-01 の決めたこと）。
- （2026-11-23）CPU テストは、デバイスを持たない `RenderGraph`（FR-RG-01 の決めたこと）で組み、取り込みは記述子だけで宣言する。「作らない」は、`CompiledGraph` の作るリソースの一覧に入らないことで確かめる。
