# FR-RHI-06 glTF メッシュの簡易描画

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3、§4）、[02_規約](../../仕様書/基盤/02_規約.md)（D-CNV-01、D-CNV-02、行列の掛け順）、[26_Project](../../仕様書/エディタ/26_Project.md) §2 の担当の分け方、[40_検証](../../仕様書/品質/40_検証.md) §3.7、§3.8、決定記録（D-ENG-03、D-ENG-52、D-ENG-53、D-TST-09、D-TST-11、D-RND-10）、規約から作った。FR-RHI-03、FR-RHI-04 の上に作る。画像テストは、01 で作ったヘッドレス実行と画像比較 CLI（FR-TST-01）で判定する。

### 受け入れ条件（仕様書のまま）

1. 法線と光の向きが既知の平面で、画素値が Lambert の式と ±2/255 以内（L2）。
2. Sponza の読み込み結果（メッシュ数、マテリアル数、三角形数、AABB）が、glTF のファイルから CPU で数えた値と完全一致（L1）。
3. Sponza の画像テスト。

簡易ライティングは、Directional ライト 1 灯の Lambert 拡散 ＋ 定数の環境光で、どちらにもベースカラーテクスチャを乗算する（Deferred 描画の骨格 FR-RND-01 までの仮のもの）。あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

glTF の読み込みは最初から Asset に置き、CPU のデータを返す。GPU への転送と解放、何を描くかは RenderPipeline に置く。RenderHardwareInterface は D3D12 の薄いラッパのまま（D-ENG-53）。名前は「glTF・テクスチャのインポータ」（FR-PRJ-06）と同じにし、FR-PRJ-06 はこのファイルを広げる（置き換えない）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Math.h` | `SDEngine::Float3`、`Float4`、`Matrix4x4` と関数 | DirectXMath のラッパ（[02_規約](../../仕様書/基盤/02_規約.md) の行列の掛け順: 行ベクトル、`v * World * View * Proj`）。左手系の視点の行列と、Reverse-Z の透視投影（near が深度 1、far が深度 0。D-CNV-02）。このまとまりで要るものだけ |
| Asset | `Asset/ModelData.h/.cpp` | `SDEngine::Asset::ModelData`、`MeshPrimitive`、`MaterialData`、`NodeData` | 中間データ。頂点（位置、法線、UV）、インデックス、マテリアルの番号、ノード（親の番号、ローカルの行列、メッシュの番号）、マテリアル（ベースカラーの係数とテクスチャのパス）。`CountMeshes()`、`CountMaterials()`、`CountTriangles()`、`ComputeBounds()`（数え方は下） |
| Asset | `Asset/GltfImporter.h/.cpp` | `SDEngine::Asset::ImportGltf(std::string_view path)` | cgltf で読み（`CGLTF_IMPLEMENTATION` はこの `.cpp` で 1 回だけ定義する）、`Result<ModelData>` を返す。読み込み時に Z を反転し、巻き順も反転する（D-CNV-01）。CPU のデータだけ（GPU のバッファを作らない） |
| RenderHardwareInterface | `RenderHardwareInterface/Texture.h/.cpp`（足す） | `Texture::CreateDepthStencil()` | `D32_FLOAT_S8X24_UINT` の深度（D-RND-10。ステンシルはまだ使わない）と DSV。クリアは 0、比較は `GREATER`（D-CNV-02） |
| RenderPipeline | `RenderPipeline/ModelUploader.h/.cpp` | `SDEngine::RenderPipeline::UploadModel(RenderHardwareInterface::Device&, const Asset::ModelData&)` | `ModelData` を GPU のバッファに載せ、テクスチャは `Asset::ImportTexture`（FR-RHI-04）で読んで `UploadTexture` で載せる。結果は `GpuModel`。破棄は、使っていたフレームの GPU の完了のあと（D-ENG-53） |
| RenderPipeline | `RenderPipeline/SimpleMeshRenderer.h/.cpp` | `SDEngine::RenderPipeline::SimpleMeshRenderer` | `GpuModel` を、カメラ、Directional ライト 1 灯、環境光で描く。頂点とマテリアルは bindless の番号をルート定数で渡す（D-ENG-03）。定数はフレームごとのリングバッファ（D-ENG-09）。光の色と強さは単位なしの係数で、露出は掛けない。シェーダの線形の値をそのまま `R8G8B8A8_UNORM` に書く（sRGB への変換はポストプロセスで作る） |
| RenderPipeline | `RenderPipeline/Camera.h` | `SDEngine::RenderPipeline::Camera` | 位置、回転（クォータニオン）、縦の画角、near、far。視点と投影の行列を作る |
| シェーダ | `Runtime/Shaders/SimpleLit.hlsl` | `VSMain`、`PSMain` | `baseColor × (lightColor × max(0, dot(N, L)) + ambient)`。`baseColor` は係数 × テクスチャ。ビルドで `Build/bin/<構成>/Shaders/` にコピーされる（D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/TestScenes.cpp`（足す） | `test_sponza` | FR-TST-01 のテストシーンの表に足す（D-TST-05、D-TST-09）。`Tests/Data/Sponza/` の Sponza を読み、決めたカメラで簡易描画する。Sponza が無いときは、理由をログに書き、SKIP の終了コード 5（描くのに要るデータが無い。D-ENG-57）で終える |
| Runtime.exe | `main.cpp`（変える） | — | 指定した glTF を読み、簡易描画する |
| ツール | `Tools/GetSponza.ps1` | — | glTF-Sample-Assets の決まったコミットから Sponza（Khronos 版）を `Tests/Data/Sponza/` に取得する（D-TST-09）。取得したファイルのハッシュを確かめる |
| テスト | `Tests/RunTests.bat`（変える） | L2 の行 | Runtime.exe の終了コード 5（描くのに要るデータが無い。FR-TST-01 の表）を、理由付きの SKIP として数える（PASS にしない。[40_検証](../../仕様書/品質/40_検証.md) §3.5）。ASCII だけで書く |

- Runtime.exe は Asset、Scene と RenderPipeline をつなぐ（[project-structure](../../project-structure.md)）。RenderPipeline は Scene を参照しない。
- Sponza は Git に入れない。`Tests/Data/Sponza/` を `.gitignore` に足す（[43_資材](../../仕様書/キャラクター/43_資材.md) §3、D-TST-09）。
- 数の定義（受け入れ条件 2）: メッシュ数は glTF の `meshes` の数、マテリアル数は `materials` の数、三角形数は全プリミティブのインデックス数 ÷ 3 の合計、AABB はノードの行列をかけたあとのシーン全体の箱（Z を反転したあと）。JSON 側も同じ定義で数える。
- Runtime.exe とテストの exe は、`Tests/Data/` を、テストの exe はビルドのときに渡す `SDENGINE_TESTS_DIR`（FR-RHI-02）の上に作った `TestDataPath()` で、Runtime.exe は `--data-dir`（無ければ exe の場所から上へたどってリポジトリの直下を探す）で引く（FR-RHI-04 と同じ）。

### 手順

1. `Core/Math.h` を作り、Reverse-Z の投影で near が 1、far が 0 になるテストを先に書く（[02_規約](../../仕様書/基盤/02_規約.md) の CPU テストの対象）。
2. `ModelData` と `GltfImporter` を作る。テストの中に書いた小さな glTF（埋め込みのバッファ）で、Z と巻き順の反転を確かめる（下の 1）。
3. `Tools/GetSponza.ps1` を作って Sponza を取得し、`.gitignore` に足す。読み込みの数を、JSON を直接数えた値と比べるテスト（下の 2）を通す。
4. 深度、`ModelUploader`、`SimpleMeshRenderer` を作り、Lambert の平面のテスト（下の 3）を通す。
5. `TestScenes.cpp` に `test_sponza` を足し、`Tests/Images/manifest.json` に行（`approved: false`）を足す。カメラの位置は候補を保存するときに決め、シーンの定義に書く。`RunTests.bat` の L2 で候補（`Tests/Images/test_sponza.png`）を保存し、次の実行で比べる（`--compare test_sponza --gpu-validation --debug-layer`。FR-TST-01、D-EDT-16）。
6. `RunTests.bat` に終了コード 5 の SKIP を足し、Sponza を消した状態で L2 の `test_sponza` が理由付きの SKIP になることを確かめる。
7. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Asset/`、`Tests/Runtime.Tests/RenderPipeline/`）

```cpp
// Asset/GltfImporterTests.cpp
TEST_CASE("glTF is converted to left-handed: Z is negated and the winding is reversed")  // D-CNV-01
{
    // 頂点 (0,0,1)、(1,0,1)、(0,1,1) とインデックス 0,1,2 の三角形を埋め込みの glTF で読み、
    // 位置の Z が -1、インデックスが 0,2,1 になる
}

TEST_CASE("Sponza counts match the values counted directly from the glTF JSON")  // 受け入れ条件 2（L1）
{
    // Sponza が無ければ「Tools/GetSponza.ps1 で取得していない」と理由を付けて SKIP（PASS にしない。40_検証 §3.5）
    const auto scene = SDEngine::Asset::ImportGltf(TestDataPath("Sponza/glTF/Sponza.gltf"));
    REQUIRE(scene.has_value());
    const ExpectedCounts expected = CountFromGltfJson(TestDataPath("Sponza/glTF/Sponza.gltf"));  // nlohmann/json で直接数える
    CHECK(scene->CountMeshes() == expected.meshes);        // meshes の数
    CHECK(scene->CountMaterials() == expected.materials);  // materials の数
    CHECK(scene->CountTriangles() == expected.triangles);  // 全プリミティブのインデックス数 ÷ 3 の合計
    CHECK(scene->ComputeBounds() == expected.bounds);      // POSITION の min / max にノードの行列をかけ、Z を反転した箱
}

// RenderPipeline/LambertTests.cpp（受け入れ条件 1。L2 の値の判定なので doctest の GPU のテストで判定する。D-TST-11）
TEST_CASE("a plane with a known normal and light direction matches the Lambert formula within 2/255")
{
    // 法線 (0,1,0) の平面を真上から描く。光の向きは N・L = 0.5 になる向き、ベースカラーは 1×1 の既知の色のテクスチャ。
    // 光の色と環境光は単位なしの係数で、露出は掛けない。描画先は R8G8B8A8_UNORM（線形の値をそのまま書く）。
    // 期待値 = baseColor × (lightColor × 0.5 + ambient)。平面の内側の全画素が、各チャンネル ±2/255 以内。
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("the depth buffer uses D32_FLOAT_S8X24_UINT with Reverse-Z")  // D-RND-10、D-CNV-02
{
    // 2 枚の平面を重ねて描き、カメラに近い方が残る。深度の形式が D32_FLOAT_S8X24_UINT、クリアは 0
}
```

- `CountFromGltfJson` はテストの中に置き、cgltf を使わずに数える（読み込みの処理と同じ間違いをしないため）。数え方は上の「数の定義」。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Lambert の式と ±2/255 | `LambertTests`（GPU で描いて読み戻す。ウィンドウを使わない。値を測る L2 なので doctest の GPU のテストで判定する。D-TST-11） | doctest の結果（`Build/test-log.txt`） |
| 2. Sponza の数の完全一致（L1） | `GltfImporterTests` の「Sponza counts」 | doctest の結果。Sponza が無いときは理由付きの SKIP の行 |
| 3. Sponza の画像テスト | `test_sponza` を `RunTests.bat` の L2 で、ヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（GPU-Based Validation を有効にする） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json`。Sponza が無いときは理由付きの SKIP の行 |
| 座標系の変換（D-CNV-01、D-CNV-02）、深度の形式（D-RND-10） | `GltfImporterTests` の変換のテスト、`Math` のテスト、`LambertTests` の深度のテスト | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。Runtime.exe の起動と L2 の実行（`--debug-layer`） | `Build/test-results.txt`、`Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 窓に Sponza が出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- Sponza の読み込みの時間を記録する（[26_Project](../../仕様書/エディタ/26_Project.md) の X-26-B。内部形式を入れるかの判断に使う）。記録の場所は [実装で確定すること](../../仕様書/実装で確定すること.md) の「FBX のための内部形式」の行。
- Sponza のテクスチャにミップが無いとき、ミップを作るか（作らなくても画像テストは決定的）。
- 同じメッシュを複数のノードが指すとき、三角形数はメッシュごとに 1 回だけ数え（上の「数の定義」）、AABB はノードごとの行列で広げる。Sponza にそういうノードがあるかを確かめ、あれば `CountFromGltfJson` も同じ数え方であることをテストのコメントに書く。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- glTF の読み込みは Asset（CPU のデータだけ）、GPU への転送と解放、描画は RenderPipeline に置く。RenderHardwareInterface は D3D12 の薄いラッパのまま（D-ENG-53）。
- 簡易ライティングの光の色と強さは単位なしの係数で、露出は掛けない。線形の値をそのまま `R8G8B8A8_UNORM` に書き、Lambert のテストもその前提で期待値を作る。
- メッシュ数は `meshes` の数、三角形数は全プリミティブのインデックス数 ÷ 3 の合計、AABB はノードの行列をかけ Z を反転したあとのシーン全体の箱。JSON 側も同じ定義で数える。
- Sponza は `Tools/GetSponza.ps1` で glTF-Sample-Assets の決まったコミットから `Tests/Data/Sponza/` に取得し、`.gitignore` に足す。無いときは理由付きの SKIP にする（D-TST-09）。
- 受け入れ条件 1 は doctest の GPU のテストで判定する（D-TST-11）。深度は `D32_FLOAT_S8X24_UINT`（D-RND-10）。
