# FR-RHI-04 bindless とテクスチャ読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3.1）、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、§3.8、決定記録（D-ENG-03、D-ENG-52、D-ENG-53、D-TST-09、D-TST-11）、規約から作った。FR-RHI-02 のルートシグネチャ（グローバル bindless の 1 種類 ＋ ルート定数。D-ENG-03）と、FR-RHI-03 の `MemoryAllocator`、`UploadRingBuffer`、`FrameResources` の上に作る。画像テストは、01 で作ったヘッドレス実行と画像比較 CLI（FR-TST-01）で判定する。

### 受け入れ条件（仕様書のまま）

1. テクスチャ付き四角形の画像テスト。

画像テストは、D-TST-04 の画像テストの行（決定的なパス、同じマシンで、平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255。値は `Tests/tolerances.json`）で判定する。比較先は、承認前は AI が保存した「候補」（U-03-4）。あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

テクスチャのファイルの読み込みは、最初から Asset に置き、CPU の画素を返す。RenderHardwareInterface は CPU の画素から GPU のテクスチャを作る API だけを持ち、GPU への転送と GPU のリソースの解放は RenderPipeline が行う（D-ENG-53）。RenderHardwareInterface は Asset を参照できないので、つなぐのはテストと RenderPipeline。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface/DescriptorHeap.h/.cpp`（変える。01 の FR-RHI-02 で最小の形を作ってある。D-PH-17） | `SDEngine::RenderHardwareInterface::DescriptorHeap` | 01 で作った、シェーダから見える CBV/SRV/UAV のヒープ（65,536 個）とサンプラのヒープ（2,048 個）に、番号の割り当てを足す: `AllocateResourceIndex()`（`Result<DescriptorIndex>`。空きが無ければ失敗）、`FreeResourceIndex(DescriptorIndex, uint64_t fence_value)`（使っていたフレームのフェンスの値と一緒に返す）、`ReclaimResourceIndices(uint64_t completed_fence_value)`。シェーダは `ResourceDescriptorHeap[index]` と `SamplerDescriptorHeap[index]` で引く（SM 6.6。D-ENG-03）。持ち主は今のまま `main.cpp` と `TestScenes.cpp`（作るのは Runtime.exe の組み立て）で、テストはテストの中で作る |
| RenderHardwareInterface | `RenderHardwareInterface/DescriptorIndexAllocator.h` | `SDEngine::RenderHardwareInterface::DescriptorIndex`、`DescriptorIndexAllocator` | 番号（`uint32_t`）の割り当てと使い回しの計算だけ（GPU を使わない。`RingAllocator` と同じ分け方）。返した番号は、そのフェンスの値を GPU が過ぎるまで使い回さない |
| RenderHardwareInterface | `RenderHardwareInterface/Buffer.h/.cpp` | `SDEngine::RenderHardwareInterface::Buffer`、`BufferDesc` | `MemoryAllocator` で確保するバッファ。`Create(Device&, const BufferDesc&)`。`BufferDesc` は `size_bytes`、`heap`（`BufferHeap::Default` / `Upload`）、`stride`（0 ならバイトアドレスバッファ）。`CreateSrv(DescriptorHeap&)` で SRV を作って `GetSrvIndex()` で番号を返す。アップロード用は `Map()` で書き込み先の `std::span<std::byte>` を返す |
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp`（足す） | `Texture::Create(Device&, const TextureDesc&)`、`CreateSrv(DescriptorHeap&)`、`GetSrvIndex()`、`GetCopyableFootprints()` | 2D テクスチャ（ミップを含む）の GPU のリソースを、コピー先の状態で作るだけ（中身は送らない）。`GetCopyableFootprints()` は、ミップごとのコピーの並び（オフセット、行のピッチ、行の数）と合計のバイト数を返す（`GetCopyableFootprints1`）。転送は RenderPipeline が行う（D-ENG-53） |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `CopyBufferToTexture(const Buffer&, uint64_t offset, Texture&, uint32_t subresource, const SubresourceFootprint&)`、`CopyUploadToTexture(const UploadRingBuffer&, const UploadAllocation&, Texture&, uint32_t subresource, const SubresourceFootprint&)` | アップロードの場所（一時的なバッファか、1 本を共有するリング。D-ENG-68）からテクスチャの 1 つのサブリソースへ写す命令を記録する |
| RenderHardwareInterface | `RenderHardwareInterface/Samplers.h/.cpp` | `SDEngine::RenderHardwareInterface::CreateDefaultSamplers()` | サンプラのヒープに、決まった番号でサンプラを作る（このテストでは点と線形の 2 つ）。番号はシェーダと共有する定数 |
| Asset | `Asset/TextureImage.h` | `SDEngine::Asset::TextureImage`、`ColorSpace` | 形式、幅、高さ、ミップごとの画素。`ColorSpace` は `Srgb` と `Linear` |
| Asset | `Asset/TextureImporter.h/.cpp` | `SDEngine::Asset::ImportTexture(std::string_view path, ColorSpace)` | DirectXTex で DDS（`LoadFromDDSFile`）と PNG（`LoadFromWICFile`）を読み、`Result<TextureImage>` を返す。`ColorSpace::Srgb` は `_SRGB` の形式にする。`.meta` のインポート設定（FR-PRJ-05）ができたら、その設定から渡す。パスは `ToWide()` で渡す（D-ENG-21）。FR-PRJ-06 はこのファイルをそのまま広げる |
| RenderPipeline | `RenderPipeline/TextureUploader.h/.cpp` | `SDEngine::RenderPipeline::TextureUploader`、`GpuTexture` | D-ENG-53 の「転送と解放は RenderPipeline」。`TextureUploader(RenderHardwareInterface::Device&, RenderHardwareInterface::DescriptorHeap&, RenderHardwareInterface::FrameResources&)`。`Upload(const Asset::TextureImage&)` は `Result<GpuTexture>`: `Texture::Create` で作り、`GetCopyableFootprints()` の大きさがリングに入るなら `FrameResources::GetUploadRing()` から（D-ENG-68）、入らなければその場で作る一時的なアップロード用の `Buffer` に画素を写し、`FrameResources::GetCommandList()` にコピーとシェーダから読む状態への遷移を記録して、`CreateSrv` する。一時的なバッファは `GetFrameFenceValue()` と一緒に持ち、`Release(GpuTexture)` したテクスチャと番号も同じく待ちの列に入れる。`Collect()` を毎フレームの `BeginFrame()` のあとに呼び、`GetCompletedFenceValue()` を過ぎたものを解放する（`DescriptorHeap::FreeResourceIndex` と `ReclaimResourceIndices` もここで呼ぶ） |
| シェーダ | `Runtime/Shaders/TexturedQuad.hlsl` | `VSMain`、`PSMain` | `SV_VertexID` で四角形を作り、ルート定数で受けたテクスチャとサンプラの番号で `ResourceDescriptorHeap` から引いて描く。ビルドで `Build/bin/<構成>/Shaders/` にコピーされる（D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/TestScenes.cpp`（足す） | `test_textured_quad` | FR-TST-01 のテストシーンの表に足す（D-TST-05、D-TST-09）。コードで作った既知の模様（16×16 の市松模様と色の帯、ミップ 1 段）の `TextureImage` を `TextureUploader::Upload` で載せ、線形のサンプラで 256×256 の描画先に描く |
| テスト | `Tests/Runtime.Tests/RenderHardwareInterface/`、`Tests/Runtime.Tests/RenderPipeline/`、`Tests/Runtime.Tests/Asset/` | `DescriptorIndexAllocatorTests`、`BindlessTests`、`TextureUploaderTests`、`TextureImportTests` | 下のテストコード |
| テスト | `Tests/Runtime.Tests/Common/TestData.h/.cpp` | `SDEngine::Tests::TestDataPath(std::string_view relative)` | `std::filesystem::path(SDENGINE_TESTS_DIR) / "Data" / relative` を UTF-8 の `std::string` で返す（D-ENG-57。`SDENGINE_TESTS_DIR` は FR-TST-01 で Runtime.Tests.vcxproj に定義済み）。`Tests/Data/` を使う最初の要件なのでここで作り、FR-RHI-06、FR-PRJ-06 などはこれを使う |
| テスト用データ | `Tests/Data/Textures/` | `known_2x2.png`、`known_4x4_mips.dds`、`Make-TestTextures.ps1` | 既知の画素の小さな PNG と DDS（ミップ 3 段）を Git に入れる。作り方のスクリプトも同じフォルダに置く（D-TST-09） |

- `d3d12.h` を読むのは RenderHardwareInterface の `.cpp` と `pch.h` だけ（[cpp-runtime](../../rules/cpp-runtime.md)）。DirectXTex のヘッダは、それを使うライブラリ（Asset）の `pch.h` に入れる（D-ENG-35）。
- 失敗しうる読み込み（ファイルが無い、壊れている）は `Result` で返す。
- テストの exe から `Tests/Data/` を引くのは、`SDENGINE_TESTS_DIR` の上に作った `TestDataPath()`（D-ENG-57。上の表）。リポジトリの直下を探す関数は作らない。

### 手順

1. FR-RHI-03 の `FrameResources` に `GetUploadRing()`、`GetFrameFenceValue()`、`GetCompletedFenceValue()` が無ければ足す（FR-RHI-03 の決めたこと）。
2. `DescriptorIndexAllocator` を作る。番号の使い回しのテスト（下の 3、GPU を使わない）を先に書く。01 で作った `DescriptorHeap` に、番号の割り当てと返し方を足す。
3. `Buffer` と `Texture::Create`、`GetCopyableFootprints`、`CommandList` のコピーを作り、テストの中で一時的なアップロード用の `Buffer` から写して、既知の画素のテクスチャを点のサンプラで画面いっぱいの四角形に描いて読み戻すテスト（下の 2）を通す。
4. `Tests/Data/Textures/` のファイルを `Make-TestTextures.ps1` で作り、`TestDataPath()` と `TextureImporter` を作って、既知の画素の DDS と PNG を読むテスト（下の 1）を通す。
5. `TextureUploader` を作り、リングに入る大きさと入らない大きさ、解放の待ち合わせのテスト（下の 4）を通す。`TextureImporter` で読んだ PNG を載せて描くテストも足す。
6. `TestScenes.cpp` に `test_textured_quad` を足す。候補は `Runtime.exe --scene test_textured_quad --frames 1 --compare Tests/Images/test_textured_quad.png --gpu-validation --debug-layer` を 1 回実行して作る（候補が無いので、描いた画像を候補として書き、マニフェストに `approved: false` の行を足して、終了コード 4 で終わる。FR-TST-01、D-EDT-16）。マニフェストは手で書かない。`RunTests.bat` の L2 は `Tests/Images/*.png` だけを回すので、次の実行から比較と決定性の検査の対象になる。
7. `RunTests.bat` を Debug と Release で実行し、`[PASS] L2 image test_textured_quad` を確かめる。

### テストコード（`Tests/Runtime.Tests/Asset/`、`Tests/Runtime.Tests/RenderHardwareInterface/`）

```cpp
// Asset/TextureImportTests.cpp（L1。GPU を使わない）
TEST_CASE("a PNG with known pixels is loaded with the same values")
{
    const auto image = SDEngine::Asset::ImportTexture(TestDataPath("Textures/known_2x2.png"),
                                                      SDEngine::Asset::ColorSpace::Srgb);
    REQUIRE(image.has_value());
    CHECK(image->width == 2);
    CHECK(image->height == 2);
    CHECK(image->format == SDEngine::Asset::TextureFormat::Rgba8UnormSrgb);  // sRGB は _SRGB の形式
    CHECK(image->mips[0].pixels == std::vector<uint8_t>{255, 0, 0, 255, 0, 255, 0, 255, /* ... */});
}

TEST_CASE("the same PNG loaded as linear uses the UNORM format")
{
    // ColorSpace::Linear で読むと、形式が Rgba8Unorm で、画素は同じ
}

TEST_CASE("a DDS with mips is loaded with every mip level")
{
    // known_4x4_mips.dds（4×4、ミップ 3 段）を読み、段の数と各段の大きさと画素が一致する
}

TEST_CASE("loading a missing file returns an error instead of throwing")
{
    CHECK_FALSE(SDEngine::Asset::ImportTexture("does_not_exist.png", SDEngine::Asset::ColorSpace::Srgb).has_value());
}

// RenderHardwareInterface/BindlessTests.cpp（GPU。点のサンプラで 1 画素ずつ写すので、結果は決定的）
TEST_CASE("a texture read through ResourceDescriptorHeap is copied exactly to the render target")
{
    // 64×64 の既知の模様のテクスチャを Texture::Create で作り、テストの中で一時的なアップロード用の Buffer に画素を書いて
    // CopyBufferToTexture で写す（RHI だけで組む）。CreateSrv の番号をルート定数で渡して、
    // 64×64 の描画先に、点のサンプラで画面いっぱいに描く。読み戻した全画素が、テクスチャの画素と一致する。
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// RenderHardwareInterface/DescriptorIndexAllocatorTests.cpp（GPU を使わない）
TEST_CASE("descriptor indices are reused only after the GPU has finished the frame")
{
    // DescriptorIndexAllocator で番号を取り、フェンスの値 5 で返す。Reclaim(4) の後は同じ番号が返らず、Reclaim(5) の後に返る
}

// RenderPipeline/TextureUploaderTests.cpp（GPU。D-ENG-53 の転送と解放）
TEST_CASE("a small texture goes through the shared upload ring")
{
    // 64×64 の TextureImage を Upload し、FrameResources::GetUploadRing() から場所を取ったこと（一時的なバッファの数が 0）と、
    // 描いて読み戻した画素が一致することを確かめる
}

TEST_CASE("a texture larger than the upload ring is uploaded through a temporary buffer")
{
    // 32 MiB を超える 4096×4096 の RGBA8 を Upload し、一時的なバッファが 1 つでき、四隅の画素を読み戻して一致する。
    // そのフレームのフェンスを GPU が過ぎて Collect() したあと、一時的なバッファの数が 0 に戻る
}

TEST_CASE("a released texture and its descriptor index are freed only after the GPU has finished the frame")
{
    // Release した直後の Collect() では待ちの列に残り、WaitIdle() のあとの Collect() で消える
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. テクスチャ付き四角形の画像テスト | 手順 6 で候補を作ったあと、`test_textured_quad` を `RunTests.bat` の L2 で、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（GPU-Based Validation を有効にする。[40_検証](../../仕様書/品質/40_検証.md) §3.1） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| bindless で正しく引けること | `BindlessTests` | doctest の結果（`Build/test-log.txt`） |
| 転送と解放（D-ENG-53）、番号の使い回し | `TextureUploaderTests`、`DescriptorIndexAllocatorTests` | doctest の結果 |
| DDS と PNG の読み込み、色空間 | `TextureImportTests` | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動と L2 の実行（`--debug-layer`） | `Build/test-results.txt`、`Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- WIC（PNG の読み込み）は、呼ぶスレッドで COM の初期化（`CoInitializeEx`）が要る。テストの exe と Runtime.exe のメインスレッドで初期化し、ワーカーで読むときの扱いを確かめる。
- 基準機（RTX Spark N1X）と Agility SDK 1.620 で、Resource Binding Tier 3 と SM 6.6 の動的なリソースが使えるか（起動時に確かめてログに出す）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- DirectXTex で読む処理は最初から Asset に置き、CPU の画素（`TextureImage`）を返す。RenderHardwareInterface は CPU の画素から GPU のテクスチャを作る API だけを持ち、転送と解放は RenderPipeline が行う（D-ENG-53）。
- 色空間は読み込みの引数 `ColorSpace` で指定し、sRGB は `_SRGB` の形式にする。`.meta` ができたら、その設定から渡す。
- ディスクリプタヒープは、CBV/SRV/UAV が 65,536、サンプラが 2,048。足りなくなったら測って増やす。
- テスト用の画像は `Tests/Data/Textures/` に置いて Git に入れ、作り方のスクリプトも同じ所に置く（D-TST-09）。
- 画像テストの順番は解決した。FR-TST-01 は 01 にあり、この要件の画像テストはそれで判定する（D-PH-14、D-TST-11）。
- （2026-11-23 に直した）RHI の `Texture::Create(Device&, const TextureDesc&)` は GPU のリソースを作るだけにし、アップロードと SRV の作成を中で行わない。アップロードの場所（1 本を共有するリング。D-ENG-68。入らなければ一時的なバッファ）の選び方、コピーの記録、解放の待ち合わせは RenderPipeline の `TextureUploader` が `FrameResources` と `DescriptorHeap` を受け取って行う（D-ENG-53 の「転送と解放は RenderPipeline、RHI は作る API だけ」）。前に書いた「`Texture::Create` の中でアップロードして SRV を作る」は取りやめた。
- （2026-11-23）`DescriptorHeap` は 01（FR-RHI-02）で作ったものに番号の割り当てを足す（新しく作らない）。番号の計算は GPU を使わない `DescriptorIndexAllocator` に分けてテストする。持ち主は今のまま Runtime.exe の組み立て（`main.cpp`、`TestScenes.cpp`）。
- （2026-11-23）テストの exe は `SDENGINE_TESTS_DIR` の上に作った `TestDataPath()`（`Tests/Runtime.Tests/Common/TestData.h`）で `Tests/Data/` を引く（D-ENG-57）。`Tests/Data/` を使う最初の要件のこの要件で作る。
- （2026-11-23）新しいテストシーンの候補は、CLI を 1 回実行して作る（FR-RG-01 の決めたこと）。`RunTests.bat` の L2 は既存の PNG だけを回し、候補を作らない。
