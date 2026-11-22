# FR-RHI-02 三角形の描画（ルートシグネチャ・PSO）

| 項目 | 内容 |
|---|---|
| まとまり | [01 画面クリアと三角形](../01_画面クリアと三角形.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表と §3.4、決定記録、規約から作った。FR-RHI-01 の `Device`、`CommandList`、`Texture`、`ReadbackBuffer` の上に作る。

### 受け入れ条件（仕様書のまま）

頂点色が既知の三角形を描き、次を満たす（L2）。

1. 重心の画素が、3 頂点の色の平均と各チャンネル ±2/255 以内。
2. 三角形の外側の画素が、すべてクリア色。
3. 三角形に覆われた画素数が、CPU で D3D のフィルルール（top-left）どおりにラスタライズした画素数と ±1% 以内。
4. スクリーンショットを「候補」として保存する（承認は、すべて作り終えたあとにまとめて行う。U-03-4、D-PH-09）。

あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RHI | `RHI/ShaderCompiler.h/.cpp` | `SDEngine::RHI::ShaderCompiler` | DXC をライブラリとして使う（`IDxcUtils`、`IDxcCompiler3`。D-ENG-03）。`Compile(path, entry_point, stage)` は `Result<ShaderBinary, ShaderError>` を返す（詳しい理由が要るので専用の型。D-ENG-20）。ターゲットは SM 6.6（`vs_6_6`、`ps_6_6`）。`#include` とホットリロードは FR-RHI-05 で足す |
| RHI | `RHI/ShaderCompiler.h` | `SDEngine::RHI::ShaderError` | コンパイラのエラーの文章（何行目のどんなエラーか）と `HRESULT` |
| RHI | `RHI/RootSignature.h/.cpp` | `SDEngine::RHI::RootSignature` | グローバル bindless のルートシグネチャ 1 種類 ＋ ルート定数（D-ENG-03）。フラグは `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` と `SAMPLER_HEAP_DIRECTLY_INDEXED`。三角形の頂点の位置と色は、ルート定数で渡す |
| RHI | `RHI/PipelineState.h/.cpp` | `SDEngine::RHI::GraphicsPipelineState` | グラフィックスの PSO。頂点シェーダ、ピクセルシェーダ、描画先の形式。深度は使わない（深度は FR-RHI-06） |
| RHI | `RHI/CommandList.h/.cpp`（足す） | `SetPipeline()`、`SetRootConstants()`、`SetViewportAndScissor()`、`Draw(vertex_count)` | 三角形を描くのに要るものだけ |
| シェーダ | `Triangle.hlsl`（置き場所は「確認したいこと」） | `VSMain`、`PSMain` | 頂点バッファを使わず、`SV_VertexID` でルート定数から位置と色を取る。色は頂点の間で線形に補間する |
| テスト | `Tests/Runtime.Tests/Common/ReferenceRasterizer.h/.cpp` | `SDEngine::Tests::CountCoveredPixels()` | CPU の参照のラスタライザ。画素の中心が三角形の内側か、辺の上なら top-left のフィルルールで決める。受け入れ条件 3 の比較先 |
| Runtime.exe | `main.cpp`（変える） | — | クリアのあとに三角形を描く（目で見る確認とスクリーンショット用） |

### 手順

1. `ShaderCompiler` を作る。テストを先に書く（下の 1）。DXC の dll（`dxcompiler.dll`、`dxil.dll`）が exe の隣にコピーされていることを確かめる（`Cpp.Packages.targets` の DXC の `.targets`）。
2. `RootSignature` と `GraphicsPipelineState` を作り、`Triangle.hlsl` で PSO を作れることを確かめる。
3. `ReferenceRasterizer` を作り、答えの分かっている小さな三角形でテストする（下の 2）。
4. `CommandList` に描画の関数を足し、三角形のテストを通す（下の 3）。
5. Runtime.exe で三角形を描き、`RunTests.bat` の Runtime.exe の起動（`--frames 3 --debug-layer`）が通ることを確かめる。

### テストコード（`Tests/Runtime.Tests/RHI/`、`Tests/Runtime.Tests/Common/`）

```cpp
// RHI/ShaderCompilerTests.cpp
TEST_CASE("ShaderCompiler compiles a vertex shader for SM 6.6")
{
    SDEngine::RHI::ShaderCompiler compiler;
    const auto binary = compiler.Compile(TRIANGLE_SHADER_PATH, "VSMain", SDEngine::RHI::ShaderStage::Vertex);
    REQUIRE(binary.has_value());
    CHECK(!binary->bytes.empty());
}

TEST_CASE("ShaderCompiler returns the compiler message for a broken shader")
{
    SDEngine::RHI::ShaderCompiler compiler;
    const auto binary = compiler.CompileSource("float4 VSMain() : SV_Position { return oops; }", "VSMain",
                                               SDEngine::RHI::ShaderStage::Vertex);
    REQUIRE_FALSE(binary.has_value());
    CHECK(binary.error().message.find("oops") != std::string::npos);
}

// Common/ReferenceRasterizerTests.cpp（参照のラスタライザ自体を、答えの分かっている形で確かめる）
TEST_CASE("the reference rasterizer covers exactly half of a square split along the diagonal by the top-left rule")
{
    // 4×4 の正方形を対角線で 2 つに分けると、対角線の上の画素の中心は、片方の三角形だけに入る。
    const uint32_t upper = SDEngine::Tests::CountCoveredPixels({0, 0}, {4, 0}, {4, 4}, 4, 4);
    const uint32_t lower = SDEngine::Tests::CountCoveredPixels({0, 0}, {4, 4}, {0, 4}, 4, 4);
    CHECK(upper + lower == 16);
}

// RHI/TriangleTests.cpp（受け入れ条件 1〜3）
TEST_CASE("a triangle with known vertex colors matches the reference")
{
    constexpr uint32_t SIZE = 256;  // 1% の判定に足りる画素数にする
    // 頂点（画素の座標）と色。重心は (128, 106.67)
    const std::array<Vertex, 3> vertices = {{{{32, 32}, {1, 0, 0}}, {{224, 64}, {0, 1, 0}}, {{128, 224}, {0, 0, 1}}}};
    // ... FR-RHI-01 のクリアのテストと同じ手順で、クリアのあとに三角形を描いて読み戻す ...

    // 1. 重心の画素: 3 頂点の色の平均と ±2/255
    // 2. 三角形の外側（ReferenceRasterizer が覆わないと答えた画素）は、すべてクリア色
    // 3. クリア色でない画素の数と、CountCoveredPixels の数の差が 1% 以内
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 受け入れ条件 2 は、外側の判定に参照のラスタライザを使う。辺の上の画素は 3 の ±1% で扱うので、2 では「参照が覆わないと答え、かつ辺から 1 画素以上離れた画素」を対象にする。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1〜3 | `TriangleTests`（GPU で描いて読み戻す。ウィンドウを使わない） | doctest の結果（`Build/test-log.txt`） |
| 参照のラスタライザが正しいこと | `ReferenceRasterizerTests` | doctest の結果 |
| 4. 候補の保存 | 「確認したいこと」の 1 が決まってから書く | — |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 窓に三角形が出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- DXC の dll が、テストの exe（`Build/tests/<構成>/`）の隣にもコピーされるか。
- SM 6.6 の `ResourceDescriptorHeap` を使うルートシグネチャのフラグが、Agility SDK 1.620 と基準機（RTX 3060 Ti）で通るか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件 4 の「候補」の保存。** 候補の置き場所とマニフェスト（`Tests/Images/manifest.json`。[40_検証](../../仕様書/品質/40_検証.md) §3.4）は、ヘッドレス実行と画像比較の CLI（FR-TST-01、02 で作る）と一緒に作るのが自然。FR-RHI-02 では候補の保存を FR-TST-01 まで待つか、それとも今、PNG と `manifest.json` を最小の形で作るか。
2. **受け入れ条件 1〜3 の「L2」を、FR-RHI-01 と同じく doctest の GPU のテストで確かめてよいか**（D-TST-08 は FR-RHI-01 だけを決めている）。
3. **シェーダのファイルの置き場所。** [project-structure](../../project-structure.md) に決まりが無い。案: `Runtime/Shaders/`（ライブラリの外にまとめ、ビルドで exe の隣の `Shaders/` にコピーする）。FR-RHI-05 のホットリロードは、このフォルダを見張る。
