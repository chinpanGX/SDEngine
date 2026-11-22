# FR-TOON-01 VRM 1.0 の読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 の S-11 の表）、D-TOON-01、D-CNV-01（Z の反転）、Q-TOON-02（VRM 1.0 だけ）、Q-TOON-03（UV アニメーションは後回し）、D-ENG-05（cgltf）、D-ENG-53（読み込みは Asset に置き、CPU のデータを返す）、[43_資材](../../仕様書/キャラクター/43_資材.md) §3、[coding-style](../../rules/coding-style.md) から作った。名前は「glTF メッシュの簡易描画」（FR-RHI-06）と「glTF・テクスチャのインポータ」（FR-PRJ-06）、「Project のフォルダツリーとアセット一覧」（FR-PRJ-01）に合わせた。

### 受け入れ条件（仕様書のまま）

CPU テスト: MToon の全項目が読め、書かれていない項目は仕様の既定値になる（既定値は下の S-11 の表）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmImporter.h/.cpp` | `SDEngine::Asset::ImportVrm(std::string_view path)` | `.vrm`（glTF 2.0 のバイナリ）を cgltf で読み、`Result<VrmModel>` を返す。glTF の部分は `ImportGltf()`（FR-RHI-06、FR-PRJ-06）と同じ道筋で `ModelData` を作り（D-TOON-01）、そのうえで `VRMC_vrm` と `VRMC_materials_mtoon` の拡張を読む。拡張の JSON は cgltf の `extensions`（生の JSON 文字列）を nlohmann/json で読む。`VRMC_vrm` が無いとき（VRM 0.x の `VRM` 拡張だけのとき）は、「VRM 0.x は読まない（Q-TOON-02）」と理由を付けて失敗を返す。CPU のデータだけを返し、GPU への転送は RenderPipeline が行う（D-ENG-53） |
| Asset | `Asset/Vrm/VrmModel.h` | `SDEngine::Asset::VrmModel` | 読み込んだ結果。`ModelData model`（メッシュ、ノードの木、テクスチャ。FR-PRJ-06 の形）、`std::vector<MToonMaterialDesc> materials`（glTF の `materials` と同じ順）、`std::vector<HumanoidBone> humanoid_bones`（Humanoid のボーン名から glTF のノードの番号）、`std::string spec_version`（`VRMC_vrm.specVersion`） |
| Asset | `Asset/Vrm/MToonMaterialDesc.h/.cpp` | `SDEngine::Asset::MToonMaterialDesc`、`MToonTextureRef` | S-11 の表の全項目。各メンバの初期値は表の既定値にする（書かれていない項目は初期値のまま残る）。テクスチャは `MToonTextureRef`（テクスチャの番号、`texCoord`、`scale`（法線の強さ）、`KHR_texture_transform` の offset、scale、rotation、texCoord）。UV Animation の 4 項目も読む（読むだけ。Q-TOON-03） |
| Asset | `Asset/Vrm/HumanoidBone.h` | `SDEngine::Asset::HumanoidBone`、`HumanoidBoneName` | `VRMC_vrm.humanoid.humanBones` の名前（`hips`、`spine` など VRM 1.0 の仕様の名前）とノードの番号。アニメーションクリップの読み込み（FR-ANIM-01）と共有する |
| Asset | `Asset/ModelData.h/.cpp`（足す） | `GetNodeHierarchy()`、`ListSubAssets()` | VRM の `ModelData` にもそのまま使える（ノード構成とサブアセット。MToon のマテリアルは種類 Material のサブアセットとして並ぶ）。「Project のドラッグ＆ドロップ」（FR-PRJ-02）の「FR-TOON-01 のあとは VRM も」に当たる |
| Editor.Core | `Project/AssetTypeResolver.cs`（FR-PRJ-01 で `.vrm` を VRM にしてある） | — | 足すものは無い。`t:VRM` で当たることをテストで確かめる（[26_Project](../../仕様書/エディタ/26_Project.md) §3.5） |
| テスト | `Tests/Runtime.Tests/Asset/VrmImporterTests.cpp` | — | 下のテストコード |
| テスト | `Tests/Editor.Tests/Project/ProjectSearchTests.cs`（FR-PRJ-07 で作ったものに足す） | — | `.vrm` が VRM の種類で並び、`t:VRM` で当たる |

- spring bone、constraint、表情（`VRMC_springBone`、`VRMC_node_constraint`、`VRMC_vrm.expressions`）は読み飛ばす（D-TOON-07。[43_資材](../../仕様書/キャラクター/43_資材.md) §3 の注）。読み飛ばした拡張の名前はログに 1 行ずつ書く。
- `KHR_texture_transform` を使っているテクスチャがあれば、読み込み時にマテリアルの名前とテクスチャの欄の名前をログに書く（決めたことの 2）。
- 座標は読み込み時に Z を反転し、巻き順も反転する（D-CNV-01。`ImportGltf()` と同じ処理を通る）。逆バインド行列の変換はスキニング（FR-TOON-05）で扱う。
- 失敗しうる読み込みは `Result` で返す。読み込みの入口は例外を捕まえる境目（D-ENG-24。nlohmann/json の例外はここで捕まえる）。

### 手順

1. `MToonMaterialDesc` を作り、S-11 の表の既定値を初期値に書く。表の「—」の項目（baseColorFactor、emissiveFactor など）は glTF の既定値（baseColorFactor = [1, 1, 1, 1]、emissiveFactor = [0, 0, 0]、テクスチャなし）にする。
2. テストを先に書く（下の 1〜4）。空の `ImportVrm()`（いつも失敗を返す）でビルドを通し、失敗を確かめる。
3. `ImportVrm()` で glTF の部分を `ImportGltf()` と共通の関数で読む（`GltfImporter.cpp` の中の、cgltf のデータから `ModelData` を作る部分を、`Asset` の中の内部関数として切り出して両方から呼ぶ）。
4. `VRMC_vrm` の `specVersion` と `humanoid.humanBones`、`VRMC_materials_mtoon` を読む。glTF の `pbrMetallicRoughness`、`alphaMode`、`alphaCutoff`、`doubleSided`、`normalTexture`、`emissiveTexture` も `MToonMaterialDesc` に入れる。
5. テストの 1〜4 を通す。`ListSubAssets()` と `GetNodeHierarchy()` に VRM の `ModelData` を渡したテスト（5）を足して通す。
6. C# の `ProjectSearchTests` に `t:VRM` の行を足して通す。

### テストコード（`Tests/Runtime.Tests/Asset/VrmImporterTests.cpp`）

```cpp
TEST_CASE("every MToon field of the bundled model matches the values read directly from its JSON")  // 受け入れ条件（前半）
{
    const auto path = AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm");
    const auto vrm = SDEngine::Asset::ImportVrm(path);
    REQUIRE(vrm.has_value());
    const nlohmann::json json = ReadGlbJsonChunk(path);  // テストの中で GLB の JSON のチャンクを直接読む（cgltf を使わない）
    REQUIRE(vrm->materials.size() == json["materials"].size());  // 13 個
    for (size_t index = 0; index < vrm->materials.size(); ++index)
    {
        CheckMToonEqualsJson(vrm->materials[index], json["materials"][index]);  // S-11 の表の全項目を 1 つずつ比べる
    }
}

TEST_CASE("fields missing from VRMC_materials_mtoon take the defaults of the S-11 table")  // 受け入れ条件（後半）
{
    // 決めたことの 1: テストの中で、MToon の拡張を空のオブジェクト（specVersion だけ）にした最小の glTF の JSON を組み立てる
    const auto vrm = SDEngine::Asset::ImportVrmFromMemory(BuildMinimalVrm(R"({"specVersion":"1.0"})"));
    REQUIRE(vrm.has_value());
    const auto& material = vrm->materials.at(0);
    CHECK(material.alpha_mode == SDEngine::Asset::AlphaMode::Opaque);
    CHECK(material.alpha_cutoff == 0.5f);
    CHECK(material.shade_color_factor == SDEngine::Float3{0.0f, 0.0f, 0.0f});
    CHECK(material.shading_toony_factor == 0.9f);
    CHECK(material.gi_equalization_factor == 0.9f);
    CHECK(material.matcap_factor == SDEngine::Float3{1.0f, 1.0f, 1.0f});
    CHECK(material.parametric_rim_fresnel_power_factor == 5.0f);
    CHECK(material.rim_lighting_mix_factor == 1.0f);
    CHECK(material.outline_width_mode == SDEngine::Asset::OutlineWidthMode::None);
    CHECK(material.outline_lighting_mix_factor == 1.0f);
    // ほかの行も S-11 の表のとおり。表を期待値の配列としてテストに持ち、ループで比べる
}

TEST_CASE("KHR_texture_transform on an MToon texture is read into the material")  // 決めたことの 2
{
    // shadeMultiplyTexture に offset (0.25, 0.5)、scale (2, 2)、rotation 0.5、texCoord 1 を付けた最小の JSON
}

TEST_CASE("a VRM 0.x file is rejected with a reason")  // Q-TOON-02
{
    // VRMC_vrm が無く、VRM 拡張だけがある最小の JSON。失敗の理由に "VRM 0.x" を含む
}

TEST_CASE("node hierarchy and sub-assets of the VRM include MToon materials")  // FR-PRJ-06 の関数をそのまま使う
{
    // 同梱のモデルで、ListSubAssets の Material の数が 13、GetNodeHierarchy の根が glTF の scene のノードと一致
}
```

- `ImportVrmFromMemory()` は、`ImportVrm()` が中で使う、バイト列から読む入口（テスト用に公開する）。
- `ReadGlbJsonChunk()`、`BuildMinimalVrm()`、`CheckMToonEqualsJson()` は `Tests/Runtime.Tests/Asset/VrmTestHelpers.h/.cpp` に置き、アニメーションクリップの読み込み（FR-ANIM-01）のテストでも使う。
- `AssetsPath()` は、`TestDataPath()`（FR-RHI-04）と同じくリポジトリの直下から `Assets/` を引く関数で、テストの共通部品に足す。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| MToon の全項目が読める | 同梱の `Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm` の 13 個のマテリアルを読み、S-11 の表の全項目の値を、ファイルの JSON から直接取った値と比べる（L1。上のテスト 1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行と、`Build/test-log.txt` |
| 書かれていない項目は既定値になる | テストの中で組み立てた、MToon の拡張の項目を省いた最小の glTF の JSON を読み、S-11 の表の既定値になることを確かめる（L1。テスト 2） | 同上 |
| （補助）`KHR_texture_transform` | テスト 3（L1） | 同上 |
| （補助）Project に並ぶ | Project の ViewModel テストで、`.vrm` が VRM の種類で並び、`t:VRM` で当たることを確かめる（L1） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- 同梱のキャラクターのモデル（`Assets/Characters/` の VRM）。ファイルはすでにその場所にある（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.1。FR-AST-01 の作業の計画で 2026-11-22 に確かめた）。表で後ろの資材の同梱（FR-AST-01）は、置き場所の検査スクリプトを作るもので、この要件の前提ではない（D-PH-14）
- glTF メッシュの簡易描画（FR-RHI-06）、glTF・テクスチャのインポータ（FR-PRJ-06）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、GUID と .meta（FR-PRJ-05）、Project の検索（FR-PRJ-07）

### 実装で確かめること

- 同梱のモデルで `KHR_texture_transform` が使われているか（読み込み時のログで分かる）。使われていなければ、MToon のシェーディング（FR-TOON-02）での扱いはテスト 3 の最小の JSON でだけ確かめる。
- cgltf が `VRMC_*` の拡張を、ルートとマテリアルの `extensions` の生の JSON として渡すこと。渡さない場合は、GLB の JSON のチャンクを nlohmann/json で読み直す。
- 同梱のモデルの `specVersion` が `"1.0"` であること（`"1.0-beta"` の場合も 1.0 として読むかは、値を見てから報告する）。

### 確認したいこと

なし（2026-11-22 の確認したことは、下の決めたことに移してある）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 既定値を確かめるテストでは、テストの中で MToon の拡張の項目を省いた最小の glTF の JSON を組み立てて読む（ファイルは足さない）。
2. MToon のテクスチャの `KHR_texture_transform` は、読んでマテリアルのデータに持ち、描画で使う。同梱のモデルで使われているかを読み込み時に記録する。
