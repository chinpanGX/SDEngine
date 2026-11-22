# FR-PRJ-06 glTF・テクスチャのインポータ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節の FBX の行、X-26-A〜C）、[02_規約](../../仕様書/基盤/02_規約.md)（D-CNV-01）、[10_RHI](../../仕様書/描画/10_RHI.md) §3.2（Q-EDT-17）、決定記録（D-ENG-53、D-ENG-56、D-CNV-09、D-TST-09）、規約から作った。FR-RHI-04 の `TextureImporter` と FR-RHI-06 の `ModelData`、`GltfImporter`、`ModelUploader` を、インポータとして広げる。「エディタの土台」でも使う。

### 受け入れ条件（仕様書のまま）

1. glTF: Sponza の画像テスト。
2. FBX: KayKit の同じモデルの FBX 版（CC0）を `Tests/` に 1〜2 個置き、変換後の頂点数、大きさ（AABB）、テクスチャが glTF 版と一致する（CPU テスト）。

### 作るファイルとクラス

読み込みを「元ファイル → メモリ上の中間データ → GPU リソース」の 2 段に分けること（X-26-A。パーサが GPU のバッファを直接作らない）は、FR-RHI-04 と FR-RHI-06 で最初から Asset（CPU のデータ）と RenderPipeline（転送と解放）に分けて作ってある（D-ENG-53。26_Project §2 の「RenderHardwareInterface の最小の経路を FR-PRJ-06 で 2 段に分ける」を置き換えた）。この要件で足すのは、サブアセットの一覧、ノード構成の問い合わせ（Q-EDT-17）に答える関数、FBX（X-26-C）、埋め込みのテクスチャ。内部形式への変換は作らない（X-26-A）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/ModelData.h/.cpp`（足す） | `SDEngine::Asset::ModelData` | ノードに名前とローカルの移動・回転・拡縮を足す。テクスチャの参照に、外部のファイルと埋め込みの画素の 2 種類を持たせる。座標系は左手系・Y-up・メートル（D-CNV-01） |
| Asset | `Asset/ModelData.h/.cpp`（足す） | `ListSubAssets(const ModelData&)`、`GetNodeHierarchy(const ModelData&)` | サブアセット（メッシュ、マテリアル、テクスチャ）の一覧と、ノード構成（Q-EDT-17 の問い合わせへの答え）を、新しい `std::vector` で返す。サブアセットは、種類、ファイルの中の順番、名前で返す。fileID は「GUID と .meta」（FR-PRJ-05）で足す（指し方は `{"guid", "fileID"}`。D-CNV-09） |
| Asset | `Asset/GltfImporter.h/.cpp`（足す） | `SDEngine::Asset::ImportGltf()` | ノードの名前と TRS、埋め込みのテクスチャ（`bufferView` の画像）を読む |
| Asset | `Asset/FbxImporter.h/.cpp` | `SDEngine::Asset::ImportFbx(std::string_view path)` | ufbx で読み、`Result<ModelData>` を返す。ファイルの上方向の軸、座標系の向き、単位を読み、ufbx の軸と単位の変換の設定で左手系・Y-up・メートルにそろえる。座標系を反転するときは巻き順も反転する。対応は、静的メッシュ、ノード階層、マテリアルの基本（拡散色と拡散テクスチャをベースカラーに、ほかは既定値）、外部と埋め込みのテクスチャ、ASCII とバイナリ。スキンとアニメーションは読まない（3.5 節） |
| Asset | `Asset/TextureImporter.h/.cpp`（足す） | `ImportTextureFromMemory(std::span<const std::byte>, ColorSpace)` | 埋め込みのテクスチャを DirectXTex（`LoadFromWICMemory`、`LoadFromDDSMemory`）で読み、`Result<TextureImage>` を返す |
| Asset | `Asset/MeshCompare.h/.cpp` | `CountUniqueVertices(const ModelData&)` | 位置、法線、UV が同じ頂点をまとめた数（meshoptimizer の `generateVertexRemap`）。受け入れ条件 2 の比べ方。シーン全体の AABB は、FR-RHI-06 の `ModelData::ComputeBounds()`（頂点の局所の箱の角をノードのワールド行列で変換する）をそのまま使い、ここには置かない |
| テスト用データ | `Tests/tolerances.json`（足す） | `fbx_gltf.bounds_error` | 40_検証 §3.7 の「FBX と glTF の読み込み結果」の行（AABB の差 ≤ 1e-5 m。単位 `"m"`）。足したら §3.9 に行を足す（手順 4） |
| RenderPipeline | `RenderPipeline/ModelUploader.h/.cpp`（足す） | `UploadModel()` | 埋め込みのテクスチャも `ImportTextureFromMemory` で読んで載せる |
| External | `External/ufbx` | — | git submodule で入れる（3.5 節の FBX のパーサ）。足し方は [libraries](../../rules/libraries.md) に従い、入れたら「入れる予定」の表から本表へ移して版を書く（D-ENG-56） |
| External | `External/meshoptimizer`（ビルドを足す） | — | `.cpp` のビルドが未設定（[libraries](../../rules/libraries.md)）。Asset.vcxproj に足し、表の「ビルド」の欄を直す |
| テスト用データ | `Tests/Data/KayKit/` | KayKit の背景の小さなモデル 1〜2 個の FBX 版と glTF 版、`LICENSE` | Git に入れる（CC0）。ライセンスの文を同じフォルダの `LICENSE` に置く（D-TST-09） |

- 失敗しうる読み込みは `Result` で返す。読み込みの入口は例外を捕まえる境目（D-ENG-24。[coding-style](../../rules/coding-style.md) の境目の書き方）。
- 元ファイルはランタイムだけが読み、エディタは GUID と `.meta` と一覧を扱う（Q-EDT-17）。ノード構成をメッセージにつなぐのは「エディタの土台」（03）で、このまとまりでは C++ の関数 `GetNodeHierarchy` だけを作る。

### 手順

1. ufbx を入れる前にライセンスを確かめ、[libraries](../../rules/libraries.md) の手順で `External/ufbx` を足し、「入れる予定」の表の行を本表に移して版とライセンスを書く（D-ENG-56）。meshoptimizer の `.cpp` を Asset.vcxproj に足す。
2. `ListSubAssets` と `GetNodeHierarchy` のテスト（下の 1）を書いて失敗を確かめてから、`ModelData` と `GltfImporter` を広げる。FR-RHI-06 のテスト（変換、Sponza の数）が通ったままであることを確かめる。
3. KayKit の背景の小さなモデルを 1〜2 個選び、FBX 版と glTF 版、`LICENSE` を `Tests/Data/KayKit/` に置く。
4. `CountUniqueVertices` のテストを書いてから作る。`Tests/tolerances.json` に `fbx_gltf.bounds_error` を足す。順番は FR-TST-05 のとおり: 40_検証 §3.7 の行（すでにある）を確かめる → §3.9 の表の最後に行（日付、対象、変更内容、理由「FR-PRJ-06」、足したあとの `tolerances.json` の SHA-256）を足す → `tolerances.json` を直す。`TolerancesHashTests`（`Tests/Runtime.Tests/Common/TolerancesHashTests.cpp`）が通ることを確かめる。
5. `FbxImporter` の比べるテスト（下の 2）を書いて失敗を確かめてから、`FbxImporter` と `ImportTextureFromMemory` を作る。
6. `ModelUploader` に埋め込みのテクスチャを足し、Sponza の画像テスト（`test_sponza`。FR-RHI-06 の候補）が通ったままであることを確かめる。
7. テスト用の FBX と Sponza の読み込みの時間を記録する（X-26-B）。
8. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Asset/`）

```cpp
// Asset/GltfImporterTests.cpp（足す）
TEST_CASE("sub-assets and the node hierarchy of a small glTF are listed")
{
    // ノード 2 つ（親子）、メッシュ 1 つ、マテリアル 1 つの埋め込みの glTF を読み、
    // ListSubAssets がメッシュ 1、マテリアル 1 を、種類、ファイルの中の順番（0）、名前で返し、
    // GetNodeHierarchy の子の親の番号が 0 になる
}

TEST_CASE("an embedded texture in glTF is loaded from memory")
{
    // bufferView に PNG を埋め込んだ glTF を読み、テクスチャの参照が埋め込みで、ImportTextureFromMemory の画素が既知の値
}

// Asset/MeshCompareTests.cpp
TEST_CASE("vertices with the same position, normal and UV are counted once")
{
    // 2 枚の三角形で 2 頂点を共有する四角形を、頂点 6 個（共有なし）で作り、CountUniqueVertices が 4
}

// Asset/FbxImporterTests.cpp（受け入れ条件 2。CPU テスト）
TEST_CASE("the FBX version of a KayKit model matches its glTF version")
{
    const auto fbx = SDEngine::Asset::ImportFbx(TestDataPath(KAYKIT_FBX));    // Tests/Data/KayKit/ の FBX
    const auto gltf = SDEngine::Asset::ImportGltf(TestDataPath(KAYKIT_GLTF)); // 同じモデルの glTF
    REQUIRE(fbx.has_value());
    REQUIRE(gltf.has_value());
    CHECK(SDEngine::Asset::CountUniqueVertices(*fbx) == SDEngine::Asset::CountUniqueVertices(*gltf));
    // 各成分の差の最大 ≤ 1e-5 m（40_検証 §3.7。値は tolerances.json から引き、直書きしない）
    CHECK(BoundsDiffer(fbx->ComputeBounds(), gltf->ComputeBounds()) <= SDEngine::Tests::GetTolerance("fbx_gltf.bounds_error"));
    CHECK(BaseColorTexturesMatch(*fbx, *gltf));  // マテリアルごとのベースカラーテクスチャの画素が完全一致
}
```

- `BaseColorTexturesMatch` は、マテリアルごとに、外部か埋め込みかに関わらず読み込んだ画素を比べる（ファイル名だけでは、埋め込みと外部の違いを比べられないため）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. glTF: Sponza の画像テスト | `test_sponza` を、インポータと `ModelUploader` の経路で、`RunTests.bat` の L2（ヘッドレス実行と画像比較 CLI。FR-TST-01）で描き、FR-RHI-06 で保存した候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json`。Sponza が無いときは理由付きの SKIP の行 |
| 2. FBX と glTF の一致（CPU テスト） | `FbxImporterTests` | doctest の結果（`Build/test-log.txt`） |
| サブアセット、ノード構成、埋め込みのテクスチャ、頂点の数え方 | `GltfImporterTests`、`MeshCompareTests` | doctest の結果 |
| 読み込みの時間の記録（X-26-B） | 手順 7 | [実装で確定すること](../../仕様書/実装で確定すること.md) の「FBX のための内部形式」の行 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 正解は glTF 版から機械で決まるので、FBX の golden の承認は要らない（3.5 節）。
- AABB の許容値 1e-5 m は、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の許容値の表にすでに行がある（D-TST-04）。`Tests/tolerances.json` に同じ値を `fbx_gltf.bounds_error`（単位 `"m"`）で足し、同じコミットで §3.9 に行とハッシュを足す（手順 4。足さないと `TolerancesHashTests` が FAIL）。
- 受け入れ条件 1 の `test_sponza` と、Sponza の数のテスト（テストスイート `RequiresSponza`）は、Sponza が無いときは FR-RHI-06 で足した理由付きの SKIP になる。

### 実装で確かめること

- ufbx の軸と単位の変換の設定で、KayKit の FBX が glTF 版と同じ向きと大きさになるか（cm と m の違い、Z-up と Y-up の違い）。
- 埋め込みのテクスチャを DirectXTex で読めるか（メモリから読む `LoadFromWICMemory` の案）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- KayKit は、建物などの背景の小さなモデルを 1〜2 個選び、FBX 版と glTF 版の両方を `Tests/Data/KayKit/` に置いて Git に入れる（CC0。D-TST-09）。
- 頂点数は、位置、法線、UV が同じ頂点をまとめた数（meshoptimizer の `generateVertexRemap`）で比べる。AABB の差は ≤ 1e-5 m とし、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の表に行を足してから実装する（D-TST-04）。
- （2026-11-23 に直した）AABB は FR-RHI-06 の `ModelData::ComputeBounds()` の 1 つだけを使い、`MeshCompare` に同じ関数を作らない（求め方は FR-RHI-06 の「AABB の求め方」）。許容値は `tolerances.json` の `fbx_gltf.bounds_error` から引き、足すときに 40_検証 §3.9 に行とハッシュを足す（FR-TST-05）。
- 「テクスチャが一致」は、マテリアルごとのベースカラーテクスチャの読み込んだ画素が完全一致すること。
- サブアセットは、このまとまりでは種類、ファイルの中の順番、名前で返し、fileID は FR-PRJ-05 で足す（指し方は `{"guid", "fileID"}`。D-CNV-09）。
- ノード構成は、このまとまりでは C++ の関数 `GetNodeHierarchy` だけを作り、メッセージにつなぐのは「エディタの土台」で行う。
- ufbx は `libraries.md` の表に版とライセンスを書き（入れるまでは「入れる予定」の表。D-ENG-56）、KayKit は `Tests/Data/KayKit/` に `LICENSE` を置く。
- 台帳（D-AST-11）: KayKit は NFR-08 の台帳（`Assets/LICENSES.json`）に `Tests/Data/KayKit/` の項目として載せる。ufbx は台帳に載せず、`libraries.md` の表で管理する。
