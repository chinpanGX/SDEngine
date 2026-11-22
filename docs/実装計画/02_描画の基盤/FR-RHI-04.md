# FR-RHI-04 bindless とテクスチャ読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3.1）、[26_Project](../../仕様書/エディタ/26_Project.md) §2 の担当の分け方、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、§3.8、決定記録、規約から作った。FR-RHI-02 のルートシグネチャ（グローバル bindless の 1 種類 ＋ ルート定数。D-ENG-03）と、FR-RHI-03 の `MemoryAllocator`、`UploadRingBuffer`、`FrameResources` の上に作る。

### 受け入れ条件（仕様書のまま）

1. テクスチャ付き四角形の画像テスト。

画像テストは、D-TST-04 の画像テストの行（決定的なパス、同じマシンで、平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で判定する。比較先は、承認前は AI が保存した「候補」（U-03-4）。あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RHI | `RHI/DescriptorHeap.h/.cpp` | `SDEngine::RHI::DescriptorHeap` | シェーダから見える CBV/SRV/UAV のヒープとサンプラのヒープを 1 つずつ持つ。シェーダは `ResourceDescriptorHeap[index]` と `SamplerDescriptorHeap[index]` で引く（SM 6.6。D-ENG-03）。大きさは「確認したいこと」の 3 |
| RHI | `RHI/DescriptorHeap.h` | `SDEngine::RHI::DescriptorIndex` | ヒープの中の番号（`uint32_t`）。空いた番号を使い回す（解放は、使っていたフレームの GPU の完了のあと） |
| RHI | `RHI/Buffer.h/.cpp` | `SDEngine::RHI::Buffer` | `MemoryAllocator` で確保するバッファ。`Create(Device&, BufferDesc)`。SRV（構造化バッファとバイトアドレスバッファ）を作り、`GetSrvIndex()` で番号を返す |
| RHI | `RHI/Texture.h/.cpp`（足す） | `Texture::Create(Device&, TextureDesc, std::span<const SubresourceData>)`、`GetSrvIndex()` | CPU の画素から 2D テクスチャ（ミップを含む）を作り、アップロードして SRV を作る。リングに入らない大きさは、その場で作る一時的なアップロードバッファで送る（FR-RHI-03 の「確認したいこと」の 2） |
| RHI | `RHI/Samplers.h/.cpp` | `SDEngine::RHI::CreateDefaultSamplers()` | サンプラのヒープに、決まった番号でサンプラを作る（このテストでは点と線形の 2 つ）。番号はシェーダと共有する定数 |
| 読み込み | `TextureLoader.h/.cpp`（ライブラリは「確認したいこと」の 1） | `LoadTextureFile(std::string_view path, ColorSpace)` | DirectXTex で DDS（`LoadFromDDSFile`）と PNG（`LoadFromWICFile`）を読み、`Result<TextureImage>` を返す（形式、幅、高さ、ミップごとの画素）。パスは `ToWide()` で渡す（D-ENG-21） |
| シェーダ | `TexturedQuad.hlsl`（置き場所は FR-RHI-02 の「確認したいこと」の 3） | `VSMain`、`PSMain` | `SV_VertexID` で四角形を作り、ルート定数で受けたテクスチャとサンプラの番号で `ResourceDescriptorHeap` から引いて描く |
| テスト | `Tests/Runtime.Tests/RHI/` | `BindlessTests`、`TextureLoadTests` | 下のテストコード |

- `d3d12.h` を読むのは RHI の `.cpp` と `pch.h` だけ（[cpp-runtime](../../rules/cpp-runtime.md)）。DirectXTex のヘッダは、それを使うライブラリの `pch.h` に入れる（D-ENG-35）。
- 失敗しうる読み込み（ファイルが無い、壊れている）は `Result` で返す。

### 手順

1. `DescriptorHeap` と `DescriptorIndex` を作る。番号の使い回しのテストを先に書く（GPU を使わない部分を分ける）。
2. `Buffer` と `Texture::Create` を作り、既知の画素のテクスチャを、点のサンプラで画面いっぱいの四角形に描いて読み戻すテスト（下の 2）を通す。
3. `TextureLoader` を作り、既知の画素の DDS と PNG を読むテスト（下の 1）を通す。テスト用のファイルは「確認したいこと」の 4。
4. テクスチャ付き四角形のテストシーン `test_textured_quad`（D-TST-05）を、画像テストの形で作る。候補の保存と比較は、ヘッドレス実行と画像比較 CLI（FR-TST-01）を使う。
5. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/RHI/`）

```cpp
// RHI/TextureLoadTests.cpp（L1。GPU を使わない）
TEST_CASE("a PNG with known pixels is loaded with the same values")
{
    const auto image = LoadTextureFile(TEST_PNG_PATH, ColorSpace::Srgb);  // 2×2 の既知の画素
    REQUIRE(image.has_value());
    CHECK(image->width == 2);
    CHECK(image->height == 2);
    CHECK(image->mips[0].pixels == std::vector<uint8_t>{255, 0, 0, 255, 0, 255, 0, 255, /* ... */});
}

TEST_CASE("a DDS with mips is loaded with every mip level")
{
    // 既知の DDS（4×4、ミップ 3 段）を読み、段の数と各段の大きさと画素が一致する
}

TEST_CASE("loading a missing file returns an error instead of throwing")
{
    CHECK_FALSE(LoadTextureFile("does_not_exist.png", ColorSpace::Srgb).has_value());
}

// RHI/BindlessTests.cpp（GPU。点のサンプラで 1 画素ずつ写すので、結果は決定的）
TEST_CASE("a texture read through ResourceDescriptorHeap is copied exactly to the render target")
{
    // 64×64 の既知の模様のテクスチャを Texture::Create で作り、GetSrvIndex() をルート定数で渡して、
    // 64×64 の描画先に、点のサンプラで画面いっぱいに描く。読み戻した全画素が、テクスチャの画素と一致する。
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. テクスチャ付き四角形の画像テスト | `test_textured_quad` をヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（GPU-Based Validation を有効にする。[40_検証](../../仕様書/品質/40_検証.md) §3.1） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| bindless で正しく引けること | `BindlessTests` | doctest の結果（`Build/test-log.txt`） |
| DDS と PNG の読み込み | `TextureLoadTests` | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。`RunTests.bat` の Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- FR-TST-01 ができる前は、受け入れ条件 1 を確かめられないので、状態は「実装済み・未検証」のままにし、L2 ができてからまとめて検証する（[development-rules](../../development-rules.md) §2.1）。

### 実装で確かめること

- WIC（PNG の読み込み）は、呼ぶスレッドで COM の初期化（`CoInitializeEx`）が要る。テストの exe と Runtime.exe のメインスレッドで初期化し、ワーカーで読むときの扱いを確かめる。
- 基準機（RTX 3060 Ti）と Agility SDK 1.620 で、Resource Binding Tier 3 と SM 6.6 の動的なリソースが使えるか（起動時に確かめてログに出す）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **DirectXTex で読む処理の置き場所。** [26_Project](../../仕様書/エディタ/26_Project.md) §2 は「FR-RHI-04 は、テクスチャのファイルを DirectXTex で読んで GPU に載せる API」とし、読み込みを 2 段に分けるのは FR-PRJ-06 としている。一方、[project-structure](../../project-structure.md) は DDS と PNG の読み込みを Asset の役割にしている（おすすめ: 最初から Asset に置き、CPU の画素（`TextureImage`）を返す。RHI は CPU の画素から GPU のテクスチャを作る API だけを持つ。RHI は Asset を参照できないので、つなぐのはテストと RenderPipeline。FR-PRJ-06 での書き直しが減る）。
2. **色空間（sRGB かリニアか）の決め方。** ベースカラーは sRGB、法線などはリニアで読む必要があるが、`.meta` のインポート設定（FR-PRJ-05）はまだ無い（おすすめ: 読み込みの引数 `ColorSpace` で指定し、sRGB は `_SRGB` の形式にする。`.meta` ができたら、その設定から渡す）。
3. **ディスクリプタヒープの大きさ。**（おすすめ: CBV/SRV/UAV は 65,536、サンプラは 2,048（シェーダから見えるサンプラのヒープの上限）。足りなくなったら測って増やす）。
4. **テスト用の画像ファイルの置き場所と作り方。** [project-structure](../../project-structure.md) に決まりが無い（おすすめ: `Tests/Data/Textures/` に、既知の画素の小さな PNG と DDS を置いて Git に入れる。作り方（スクリプト）も同じ所に残す）。
5. **画像テストの順番。** 受け入れ条件 1 はヘッドレス実行と画像比較 CLI（FR-TST-01）を使うが、FR-TST-01 はこのまとまりの最後にある。FR-TST-01 の「確認したいこと」の 1 で、まとめて決める。
