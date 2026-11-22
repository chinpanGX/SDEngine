# FR-RHI-02 三角形の描画（ルートシグネチャ・PSO）

| 項目 | 内容 |
|---|---|
| まとまり | [01 画面クリアと三角形](../01_画面クリアと三角形.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表と §3.1、§3.4、決定記録（D-TST-11、D-ENG-52、D-ENG-53、D-TST-09）、規約から作った。FR-RHI-01 の `Device`、`CommandList`、`Texture`、`ReadbackBuffer` の上に作る。

### 受け入れ条件（仕様書のまま）

頂点色が既知の三角形を描き、次を満たす（L2）。

1. 重心の画素が、3 頂点の色の平均と各チャンネル ±2/255 以内。
2. 三角形の外側の画素（CPU の参照のラスタライザが覆わないと答え、かつ辺から 1 画素以上離れた画素。辺の上の画素は 3 で扱う。D-TST-13）が、すべてクリア色。
3. 三角形に覆われた画素数が、CPU で D3D のフィルルール（top-left）どおりにラスタライズした画素数と ±1% 以内。
4. スクリーンショットを「候補」として保存する（承認は、すべて作り終えたあとにまとめて行う。U-03-4、D-PH-09）。

あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/ShaderCompiler.h/.cpp` | `SDEngine::RenderHardwareInterface::ShaderCompiler` | DXC をライブラリとして使う（`IDxcUtils`、`IDxcCompiler3`。D-ENG-03）。`Compile(path, entry_point, stage)` は `Result<ShaderBinary, ShaderError>` を返す（詳しい理由が要るので専用の型。D-ENG-20）。ターゲットは SM 6.6（`vs_6_6`、`ps_6_6`）。D3D12 のオブジェクトに触らないので、のちにワーカーから呼んでよい（D-ENG-53 の (3)）。`#include` とホットリロードは FR-RHI-05 で足す |
| RenderHardwareInterface | `RenderHardwareInterface/ShaderCompiler.h` | `SDEngine::RenderHardwareInterface::ShaderError` | コンパイラのエラーの文章（何行目のどんなエラーか）と `HRESULT` |
| RenderHardwareInterface | `RenderHardwareInterface/RootSignature.h/.cpp` | `SDEngine::RenderHardwareInterface::RootSignature` | グローバル bindless のルートシグネチャ 1 種類 ＋ ルート定数（D-ENG-03）。フラグは `CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED` と `SAMPLER_HEAP_DIRECTLY_INDEXED`。三角形の頂点の位置と色は、ルート定数で渡す |
| RenderHardwareInterface | `RenderHardwareInterface/PipelineState.h/.cpp` | `SDEngine::RenderHardwareInterface::GraphicsPipelineState` | グラフィックスの PSO。頂点シェーダ、ピクセルシェーダ、描画先の形式。深度は使わない（深度は FR-RHI-06） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `SetPipeline()`、`SetRootConstants()`、`SetViewportAndScissor()`、`Draw(vertex_count)` | 三角形を描くのに要るものだけ |
| RenderHardwareInterface | `RenderHardwareInterface/Device.h/.cpp`（足す） | `DeviceDesc::enable_gpu_based_validation` | GPU-Based Validation を有効にする。描画が変わる要件の L2 で使う（[40_検証](../../仕様書/品質/40_検証.md) §3.1）。下の三角形のテストで有効にする |
| シェーダ | `Runtime/Shaders/Triangle.hlsl` | `VSMain`、`PSMain` | 頂点バッファを使わず、`SV_VertexID` でルート定数から位置と色を取る。色は頂点の間で線形に補間する。`Runtime/Shaders/` は、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52 の (5)）。テストの exe の隣（`Build/tests/<構成>/Shaders/`）にもコピーする |
| Asset | `Asset/ImageFile.h/.cpp` | `SDEngine::Asset::SaveImagePng()` | RGBA8 の画素（`std::span<const uint8_t>`、幅、高さ）を DirectXTex（WIC）で PNG に書く。受け入れ条件 4 の候補の保存に使う。読み込み（`LoadImagePng()`）は FR-TST-01 で足す（画像の読み込みは Asset で CPU のデータを返す。D-ENG-53 の (2)） |
| テスト | `Tests/Runtime.Tests/Common/ReferenceRasterizer.h/.cpp` | `SDEngine::Tests::CountCoveredPixels()`、`IsCovered()` | CPU の参照のラスタライザ。画素の中心が三角形の内側か、辺の上なら top-left のフィルルールで決める。受け入れ条件 2、3 の比較先 |
| テスト | `Tests/Runtime.Tests/Runtime.Tests.vcxproj`（変える） | `SDENGINE_TESTS_DIR` | リポジトリの `Tests/` の場所をプリプロセッサの定義で渡す（候補の PNG の書き先）。Asset の参照を足す |
| Runtime.exe | `main.cpp`（変える） | — | クリアのあとに三角形を描く（目で見る確認とスクリーンショット用） |

- 三角形の大きさ（256×256）、頂点、色、クリア色は、下の `TriangleTests` の値に決める。「ヘッドレス実行と画像比較 CLI」（FR-TST-01）の `test_triangle` は同じ値で描き、この要件が書いた候補と比べる（値が違えば、そこで FAIL になって気づく）。
- Asset は今のまま Core に依存し、DirectXTex を参照に足す（[libraries](../../rules/libraries.md) の DirectXTex）。

### 手順

1. `ShaderCompiler` を作る。テストを先に書く（下の 1）。DXC の dll（`dxcompiler.dll`、`dxil.dll`）が exe の隣にコピーされていることを確かめる（`Cpp.Packages.targets` の DXC の `.targets`）。
2. `Runtime/Shaders/` を作り、ビルドで `Build/bin/<構成>/Shaders/` とテストの exe の隣にコピーされるようにする。
3. `RootSignature` と `GraphicsPipelineState` を作り、`Triangle.hlsl` で PSO を作れることを確かめる。
4. `ReferenceRasterizer` を作り、答えの分かっている小さな三角形でテストする（下の 2）。
5. `CommandList` に描画の関数を、`DeviceDesc` に `enable_gpu_based_validation` を足して、三角形のテストを通す（下の 3。受け入れ条件 1〜3）。
6. `Asset::SaveImagePng` を作り、三角形のテストの最後に候補を書く（下の 3。受け入れ条件 4）。書いた `Tests/Images/test_triangle.png` を開いて、三角形が写っていることを確かめる。
7. Runtime.exe で三角形を描き、`RunTests.bat` の Runtime.exe の起動（`--frames 3 --debug-layer`）が通ることを確かめる。

### テストコード（`Tests/Runtime.Tests/RenderHardwareInterface/`、`Tests/Runtime.Tests/Common/`）

```cpp
// RenderHardwareInterface/ShaderCompilerTests.cpp（TRIANGLE_SHADER_PATH はテストの exe の隣の Shaders/Triangle.hlsl）
TEST_CASE("ShaderCompiler compiles a vertex shader for SM 6.6")
{
    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary = compiler.Compile(TRIANGLE_SHADER_PATH, "VSMain", SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
    REQUIRE(binary.has_value());
    CHECK(!binary->bytes.empty());
}

TEST_CASE("ShaderCompiler returns the compiler message for a broken shader")
{
    SDEngine::RenderHardwareInterface::ShaderCompiler compiler;
    const auto binary = compiler.CompileSource("float4 VSMain() : SV_Position { return oops; }", "VSMain",
                                               SDEngine::RenderHardwareInterface::ShaderStage::Vertex);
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

// RenderHardwareInterface/TriangleTests.cpp（受け入れ条件 1〜4。値を測る L2 を doctest の GPU のテストで判定する。D-TST-11）
TEST_CASE("a triangle with known vertex colors matches the reference")
{
    constexpr uint32_t SIZE = 256;  // 1% の判定に足りる画素数にする
    constexpr std::array<float, 4> CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};  // FR-RHI-01 と同じ
    // 頂点（画素の座標）と色。重心は (128, 106.67)
    const std::array<Vertex, 3> vertices = {{{{32, 32}, {1, 0, 0}}, {{224, 64}, {0, 1, 0}}, {{128, 224}, {0, 0, 1}}}};

    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
    REQUIRE(device.has_value());
    // ... FR-RHI-01 のクリアのテストと同じ手順で、クリアのあとに三角形を描いて読み戻し、pixels に入れる ...

    // 1. 重心の画素: 3 頂点の色の平均と ±2/255
    // 2. 三角形の外側（参照が覆わないと答え、辺から 1 画素以上離れた画素）は、すべてクリア色
    // 3. クリア色でない画素の数と、CountCoveredPixels の数の差が 1% 以内
    CHECK((*device)->GetDebugMessageCount() == 0);

    // 4. 1〜3 が通ったら、候補が無いときだけ Tests/Images/test_triangle.png に書く（上書きしない）
    const std::filesystem::path candidate = std::filesystem::path(SDENGINE_TESTS_DIR) / "Images" / "test_triangle.png";
    if (!std::filesystem::exists(candidate))
    {
        REQUIRE(SDEngine::Asset::SaveImagePng(candidate, pixels, SIZE, SIZE).has_value());
    }
    CHECK(std::filesystem::exists(candidate));
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 受け入れ条件 2 は、外側の判定に参照のラスタライザを使う。辺の上の画素は 3 の ±1% で扱うので、2 では「参照が覆わないと答え、かつ辺から 1 画素以上離れた画素」を対象にする。
- 候補がすでにあれば上書きしない。承認された golden を検証のために書き換えないため（[development-rules](../../development-rules.md) §2.2）。候補との比べ直しは、FR-TST-01 から `Runtime.exe --compare` で行う。
- 許容値（±2/255、±1%）は、今はテストに直書きする。FR-TST-01 で `Tests/tolerances.json` に移す（FR-TST-05 の決めたことの 1）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1〜3 | `TriangleTests`（GPU で描いて読み戻す。ウィンドウを使わない。Debug Layer と GPU-Based Validation を有効にする。D-TST-11） | doctest の結果（`Build/test-log.txt`） |
| 参照のラスタライザが正しいこと | `ReferenceRasterizerTests` | doctest の結果 |
| 4. 候補の保存 | `Tests/Images/test_triangle.png` が無い状態で `RunTests.bat` を回し、256×256 の PNG が書かれ、三角形が写っていることを開いて確かめる。マニフェストの項目は FR-TST-01 で作る | `Tests/Images/test_triangle.png`（Git に入れる。D-TST-09）、`Build/test-log.txt` |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 窓に三角形が出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- DXC の dll が、テストの exe（`Build/tests/<構成>/`）の隣にもコピーされるか。
- SM 6.6 の `ResourceDescriptorHeap` を使うルートシグネチャのフラグが、Agility SDK 1.620 と基準機（RTX Spark N1X）で通るか。
- GPU-Based Validation を有効にしたときのテストの時間。遅すぎるときは、測った時間を記録して利用者に聞く（NFR-02）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 4 の候補は、この要件の中で `Tests/Images/test_triangle.png` に書く（PNG は `Asset::SaveImagePng`。候補が無いときだけ書く）。マニフェスト（`Tests/Images/manifest.json`）は FR-TST-01 で作る（D-TST-11、D-TST-09）。
2. 受け入れ条件 1〜3 の L2 は、FR-RHI-01 と同じく doctest の GPU のテストで判定する（D-TST-11）。
3. シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする。FR-RHI-05 のホットリロードは、コピー先ではなく元のフォルダ `Runtime/Shaders/` を見張る（D-ENG-52 の (5)、D-ENG-57）。
