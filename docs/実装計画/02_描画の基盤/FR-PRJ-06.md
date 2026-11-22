# FR-PRJ-06 glTF・テクスチャのインポータ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md) §2、3.5 節の FBX の行、X-26-A〜C）、[02_規約](../../仕様書/基盤/02_規約.md)（D-CNV-01）、[10_RHI](../../仕様書/描画/10_RHI.md) §3.2（Q-EDT-17）、決定記録、規約から作った。FR-RHI-04（テクスチャ）と FR-RHI-06（glTF）の読み込みを、インポータとしてまとめ直す。「エディタの土台」でも使う。

### 受け入れ条件（仕様書のまま）

1. glTF: Sponza の画像テスト。
2. FBX: KayKit の同じモデルの FBX 版（CC0）を `Tests/` に 1〜2 個置き、変換後の頂点数、大きさ（AABB）、テクスチャが glTF 版と一致する（CPU テスト）。

### 作るファイルとクラス

インポータがすること（[26_Project](../../仕様書/エディタ/26_Project.md) §2 の担当の分け方）: 読み込みを「元ファイル → メモリ上の中間データ → GPU リソース」の 2 段に分ける（X-26-A。パーサが GPU のバッファを直接作らない）、サブアセットの一覧を出す、ノード構成の問い合わせ（Q-EDT-17）に答える、FBX を足す（X-26-C）。内部形式への変換は作らない（X-26-A）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/ModelData.h` | `SDEngine::Asset::ModelData` | 中間データ。メッシュ（頂点、インデックス、マテリアルの番号）、マテリアル（ベースカラーの係数とテクスチャの参照）、ノード（名前、親の番号、ローカルの移動・回転・拡縮、メッシュの番号）、テクスチャの参照（外部のファイルか、埋め込みの画素）。座標系は左手系・Y-up・メートル（D-CNV-01） |
| Asset | `Asset/GltfImporter.h/.cpp` | `SDEngine::Asset::ImportGltf(std::string_view path)` | cgltf で読み、`Result<ModelData>` を返す。Z と巻き順を反転する（D-CNV-01）。FR-RHI-06 の `GltfLoader` を、ノードとサブアセットを持つ形に広げて置き換える |
| Asset | `Asset/FbxImporter.h/.cpp` | `SDEngine::Asset::ImportFbx(std::string_view path)` | ufbx で読み、`Result<ModelData>` を返す。ファイルの上方向の軸、座標系の向き、単位を読み、ufbx の軸と単位の変換の設定で左手系・Y-up・メートルにそろえる。座標系を反転するときは巻き順も反転する。対応は、静的メッシュ、ノード階層、マテリアルの基本（拡散色と拡散テクスチャをベースカラーに、ほかは既定値）、外部と埋め込みのテクスチャ、ASCII とバイナリ。スキンとアニメーションは読まない（3.5 節） |
| Asset | `Asset/TextureImporter.h/.cpp` | `SDEngine::Asset::ImportTexture(std::string_view path, ColorSpace)` | DirectXTex で DDS と PNG を読み、`Result<TextureImage>` を返す（FR-RHI-04 の `TextureLoader` を置き換える） |
| Asset | `Asset/ModelData.h/.cpp` | `ListSubAssets(const ModelData&)`、`GetNodeHierarchy(const ModelData&)` | サブアセット（メッシュ、マテリアル、テクスチャ）の一覧と、ノード構成（Q-EDT-17 の問い合わせへの答え）を、新しい `std::vector` で返す |
| RenderPipeline | `RenderPipeline/ModelUploader.h/.cpp` | `SDEngine::RenderPipeline::UploadModel()` | 2 段目。`ModelData` と `TextureImage` から GPU のバッファとテクスチャを作る（GPU への転送は RenderPipeline。[project-structure](../../project-structure.md)） |
| External | `External/ufbx` | — | git submodule で入れる（3.5 節の FBX のパーサ）。足し方は [libraries](../../rules/libraries.md) に従う |

- 失敗しうる読み込みは `Result` で返す。読み込みの入口は例外を捕まえる境目（D-ENG-24。[coding-style](../../rules/coding-style.md) の境目の書き方）。
- 元ファイルはランタイムだけが読み、エディタは GUID と `.meta` と一覧を扱う（Q-EDT-17）。

### 手順

1. ufbx を入れる前にライセンスを確かめ、[libraries](../../rules/libraries.md) の手順で `External/ufbx` を足し、表に行を足す。NFR-08 の台帳に載せる（3.5 節）。
2. `ModelData` を作り、FR-RHI-06 の `GltfLoader` を `GltfImporter` に置き換える。FR-RHI-06 のテスト（変換、Sponza の数）が通ったままであることを確かめる。
3. `ListSubAssets` と `GetNodeHierarchy` のテスト（下の 1）を書いて失敗を確かめてから作る。
4. `TextureImporter` を作り、FR-RHI-04 の `TextureLoader` を置き換える。
5. KayKit のモデル（FBX 版と glTF 版）を `Tests/` に置き、`FbxImporter` の比べるテスト（下の 2）を書いて失敗を確かめてから作る。
6. `ModelUploader` を作り、Sponza の画像テスト（`test_sponza`）をインポータの経路で通す。
7. テスト用の FBX と Sponza の読み込みの時間を記録する（X-26-B）。
8. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Asset/`）

```cpp
// Asset/GltfImporterTests.cpp
TEST_CASE("sub-assets and the node hierarchy of a small glTF are listed")
{
    // ノード 2 つ（親子）、メッシュ 1 つ、マテリアル 1 つの埋め込みの glTF を読み、
    // ListSubAssets がメッシュ 1、マテリアル 1 を返し、GetNodeHierarchy の子の親の番号が 0 になる
}

// Asset/FbxImporterTests.cpp（受け入れ条件 2。CPU テスト）
TEST_CASE("the FBX version of a KayKit model matches its glTF version")
{
    const auto fbx = SDEngine::Asset::ImportFbx(KAYKIT_FBX_PATH);
    const auto gltf = SDEngine::Asset::ImportGltf(KAYKIT_GLTF_PATH);
    REQUIRE(fbx.has_value());
    REQUIRE(gltf.has_value());
    CHECK(CountVertices(*fbx) == CountVertices(*gltf));        // 数え方は確認したいこと 2
    CHECK(BoundsMatch(ComputeBounds(*fbx), ComputeBounds(*gltf)));  // 許容値は確認したいこと 2
    CHECK(BaseColorTexturesMatch(*fbx, *gltf));                 // 比べ方は確認したいこと 3
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. glTF: Sponza の画像テスト | `test_sponza` を、インポータと `ModelUploader` の経路で、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` |
| 2. FBX と glTF の一致（CPU テスト） | `FbxImporterTests` | doctest の結果（`Build/test-log.txt`） |
| サブアセットとノード構成 | `GltfImporterTests` | doctest の結果 |
| 読み込みの時間の記録（X-26-B） | 手順 7 | 記録の場所は FR-RHI-06 と同じ（[実装で確定すること](../../仕様書/実装で確定すること.md) の「FBX のための内部形式」の行） |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 受け入れ条件 1 は FR-TST-01 ができるまで確かめられないので、それまでは「実装済み・未検証」のままにする（[development-rules](../../development-rules.md) §2.1）。
- 正解は glTF 版から機械で決まるので、FBX の golden の承認は要らない（3.5 節）。

### 実装で確かめること

- ufbx の軸と単位の変換の設定で、KayKit の FBX が glTF 版と同じ向きと大きさになるか（cm と m の違い、Z-up と Y-up の違い）。
- 埋め込みのテクスチャを DirectXTex で読めるか（メモリから読む `LoadFromWICMemory` の案）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **KayKit のどのモデルを使い、どこに置くか。** 仕様書は「`Tests/` に 1〜2 個」とだけ書き、glTF 版をどこに置くかも決めていない（おすすめ: 建物などの背景の小さなモデルを 1〜2 個選び、FBX 版と glTF 版の両方を `Tests/Data/KayKit/` に置いて Git に入れる（CC0）。置き場所は FR-RHI-04 の「確認したいこと」の 4 と揃える）。
2. **「頂点数」の数え方と、AABB の「一致」の許容値。** FBX はポリゴンの頂点ごとに値を持つので、そのままでは glTF と頂点数が合わない。単位の変換で浮動小数の誤差も出る（おすすめ: 位置、法線、UV が同じ頂点をまとめた数（meshoptimizer の `generateVertexRemap`）で比べる。AABB の差は ≤ 1e-5 m とし、[40_検証](../../仕様書/品質/40_検証.md) §3.7 の表に行を足してから実装する（D-TST-04））。
3. **「テクスチャが一致」の意味。**（おすすめ: マテリアルごとのベースカラーテクスチャについて、読み込んだ画素が完全一致すること。ファイル名だけでは、埋め込みと外部の違いを比べられないため）。
4. **サブアセットの指し方。** ファイルの中の ID（fileID）は `.meta`（GUID と .meta、FR-PRJ-05）で持つが、FR-PRJ-05 は Volume のコアと Inspector のあとに作る（U-02）（おすすめ: このまとまりでは、種類、ファイルの中の順番、名前で返し、fileID は FR-PRJ-05 で足す）。
5. **ノード構成の問い合わせの返し方。** メッセージの形は通信と同期（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md)）で決まり、「エディタの土台」で作る（おすすめ: このまとまりでは C++ の関数 `GetNodeHierarchy` だけを作り、メッセージにつなぐのは「エディタの土台」で行う）。
6. **ufbx と KayKit の台帳への載せ方。** 3.5 節は ufbx を「NFR-08 の台帳に載せる」とするが、NFR-08 の台帳（`Assets/LICENSES.json`）の対象は `Assets/` とエディタのリソースのファイルで、`External/` のライブラリと `Tests/` の KayKit は対象に入っていない。また D-ENG-05 は「2026-11-21 に ufbx を足した。入れた版は libraries.md」とするが、[libraries](../../rules/libraries.md) の表に ufbx の行がまだ無い（おすすめ: ufbx は `libraries.md` の表に版とライセンスを書き、KayKit は `Tests/Data/KayKit/` に LICENSE を置く。台帳の対象を広げるかは利用者が決める）。
