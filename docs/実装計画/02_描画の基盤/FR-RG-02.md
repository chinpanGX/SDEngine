# FR-RG-02 実行順とバリアの自動決定

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.1（GPU-Based Validation）、決定記録、規約から作った。FR-RG-01 の登録の形の上に、`Compile()` の中身を足す。Enhanced Barriers への切り替え（FR-RG-07）は「仕上げ」で行い、ここでは従来の `ResourceBarrier` を使う（D-RG-02）。

### 受け入れ条件（仕様書のまま）

1. Debug Layer のバリアの警告が 0。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderGraph | `RenderGraph/RenderGraphCompiler.h/.cpp` | `SDEngine::RenderGraph::Detail::BuildExecutionOrder()` | 宣言（どのパスがどのリソースを読み書きするか）から依存を作り、実行順を決める。依存の無いパスどうしは登録の順を保つ（結果を決定的にするため）。GPU を使わない |
| RenderGraph | `RenderGraph/RenderGraphCompiler.h/.cpp` | `SDEngine::RenderGraph::Detail::PlanBarriers()` | 実行順に沿ってリソースごとの状態を追い、各パスの前に要る状態の遷移（前の状態、次の状態）の一覧を作る。結果は `CompiledGraph`（実行順、パスごとのバリアの一覧）に入れる。GPU を使わない |
| RenderGraph | `RenderGraph/RenderGraph.cpp`（変える） | `Compile()`、`Execute()` | `Compile()` で上の 2 つを呼ぶ。`Execute()` は、各パスの `execute` の前に、そのパスのバリアをまとめて 1 回で出す |
| RenderGraph | `RenderGraph/RenderGraphBuilder.h`（足す） | 読み書きの種類 | `Read`、`Write` が、リソースをどう使うか（シェーダから読む、描画先、深度、UAV、コピー）を受け取る。形は「確認したいこと」の 1 |
| RHI | `RHI/CommandList.h/.cpp`（足す） | `ResourceBarriers(std::span<const ResourceTransition>)` | 遷移の並びを 1 回の `ResourceBarrier` で出す。FR-RHI-01 の `Transition()` は残す |
| RHI | `RHI/ResourceState.h` | `SDEngine::RHI::ResourceState` | `enum class`。RHI の公開ヘッダに `d3d12.h` を出さないために、自前の状態の型を置き、`.cpp` で `D3D12_RESOURCE_STATES` に変える |
| RHI | `RHI/Device.h/.cpp`（足す） | `DeviceDesc::enable_gpu_based_validation` | GPU-Based Validation を有効にする。描画が変わる要件の L2 で有効にする（[40_検証](../../仕様書/品質/40_検証.md) §3.1） |

- `Compile()` は毎フレーム通るので、中の一覧は使い回す（D-ENG-37）。
- 状態は、まずリソース全体（全サブリソース）で追う。ミップごとの状態が要る機能が出たら、そのときに広げる。

### 手順

1. `ResourceState` と、`Read`、`Write` の読み書きの種類を足す（「確認したいこと」の 1 が決まってから）。
2. `BuildExecutionOrder` のテスト（下の 1）を書いて失敗を確かめてから作る。
3. `PlanBarriers` のテスト（下の 2）を書いて失敗を確かめてから作る。
4. `CommandList::ResourceBarriers` と `Execute()` のバリアの発行を作る。
5. `DeviceDesc::enable_gpu_based_validation` を足し、FR-RG-01 の 3 パスのテストを GPU-Based Validation を有効にして通す（下の 3）。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RenderGraph/`）

```cpp
// RenderGraph/ExecutionOrderTests.cpp（GPU を使わない）
TEST_CASE("the dependency of each pass points to the last pass that wrote the resource it reads")
{
    // A（X を Create して Write）、B（X を Read、Y を Create して Write）、C（Y を Read）
    // B は A に、C は B に依存し、実行順は A、B、C
}

TEST_CASE("independent passes keep the registration order")
{
    // 依存の無い 3 パスは、登録の順のまま
}

// 登録の順と宣言が食い違うとき（まだ誰も書いていないリソースを読む）の期待値は、「確認したいこと」の 3 が決まってから足す

// RenderGraph/BarrierPlanTests.cpp（GPU を使わない）
TEST_CASE("a texture written as a render target and then read gets RenderTarget -> ShaderResource before the reader")
{
    // A が T を描画先として Write、B が T を Read（シェーダから読む）
    // B の前のバリア: T を RenderTarget -> PixelShaderResource。A の前には T の作成時の状態からの遷移
}

TEST_CASE("no barrier is emitted when the state does not change")
{
    // 2 つのパスが続けて T を Read するとき、2 つ目の前にはバリアが無い
}

// RenderGraph/BarrierValidationTests.cpp（GPU。受け入れ条件 1）
TEST_CASE("the three-pass graph runs with GPU-based validation and no barrier warnings")
{
    auto device = SDEngine::RHI::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    // FR-RG-01 の 3 パスを 3 フレーム回す
    CHECK((*device)->GetDebugMessageCount() == 0);  // バリアの警告を含む、すべてのエラーと警告
}
```

- 受け入れ条件は「バリアの警告が 0」だが、Debug Layer のエラーと警告をすべて数えて 0 で判定する（NFR-02 のほうが広い）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Debug Layer のバリアの警告が 0 | `BarrierValidationTests`（Debug Layer と GPU-Based Validation を有効にして GPU で回す） | doctest の結果（`Build/test-log.txt`）と、Debug Layer の数のログ |
| 実行順の決め方 | `ExecutionOrderTests` | doctest の結果 |
| バリアの一覧 | `BarrierPlanTests` | doctest の結果 |
| 画像が変わらないこと | FR-RG-01 の 3 パスの画像テスト（FR-TST-01） | `Build/test-results.txt` の L2 の行 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- GPU-Based Validation を有効にすると遅くなるので、`RunTests.bat` の L1 の時間がどれだけ延びるか。延びが大きければ、有効にするテストを絞る（毎回の L0 では使わない。[40_検証](../../仕様書/品質/40_検証.md) §3.1）。
- コミットされたリソースの作成時の状態と、最初のパスの状態の遷移が、Debug Layer に警告されないか（`COMMON` からの暗黙の昇格の扱い）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`Read` と `Write` に、リソースの使い方をどう渡すか。** 仕様書は `Read` / `Write` だけを書くが、バリアの状態を決めるには使い方（シェーダから読む、描画先、深度、UAV、コピー）が要る（おすすめ: `Read(handle, Access)`、`Write(handle, Access)` にし、`Access` の既定を `Read` はシェーダから読む、`Write` は描画先にする。深度、UAV、コピーは明示する）。
2. **循環した宣言の扱い。** 同じリソースを 2 つのパスが互いに読み書きすると、実行順が決まらない（おすすめ: `Compile()` で見つけたらプログラムのバグとして `SDEngine::Check` で止める。毎フレームのループの中では例外を投げない（D-ENG-24））。
3. **「実行順を自動で決める」の範囲。** 登録の順を並べ替えることまで含むか、登録の順を基本にして依存（どのパスがどのパスの出力を読むか）を求め、カリング、バリア、のちの Async Compute（FR-RG-08）に使うことか（おすすめ: Unity と同じく登録の順を基本にし、依存はそこから求める。まだどのパスも書いていないリソースを読む宣言は、プログラムのバグとして `SDEngine::Check` で止める）。
