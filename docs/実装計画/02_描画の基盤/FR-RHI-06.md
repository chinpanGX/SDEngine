# FR-RHI-06 glTF メッシュの簡易描画

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [10_RHI](../../仕様書/描画/10_RHI.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[10_RHI](../../仕様書/描画/10_RHI.md) §2、§3、§4）、[02_規約](../../仕様書/基盤/02_規約.md)（D-CNV-01、D-CNV-02、行列の掛け順）、[26_Project](../../仕様書/エディタ/26_Project.md) §2 の担当の分け方、[40_検証](../../仕様書/品質/40_検証.md) §3.7、§3.8、決定記録、規約から作った。FR-RHI-03、FR-RHI-04 の上に作る。

### 受け入れ条件（仕様書のまま）

1. 法線と光の向きが既知の平面で、画素値が Lambert の式と ±2/255 以内（L2）。
2. Sponza の読み込み結果（メッシュ数、マテリアル数、三角形数、AABB）が、glTF のファイルから CPU で数えた値と完全一致（L1）。
3. Sponza の画像テスト。

簡易ライティングは、Directional ライト 1 灯の Lambert 拡散 ＋ 定数の環境光で、どちらにもベースカラーテクスチャを乗算する（Deferred 描画の骨格 FR-RND-01 までの仮のもの）。あわせて、Debug Layer のエラーと警告が 0（NFR-02）。

### 作るファイルとクラス

置き場所のライブラリは「確認したいこと」の 1。下の表は、おすすめの案（読み込みは Asset、描画は RenderPipeline）で書く。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Math.h` | `SDEngine::Float3`、`Float4`、`Matrix4x4` と関数 | DirectXMath のラッパ（[02_規約](../../仕様書/基盤/02_規約.md) の行列の掛け順: 行ベクトル、`v * World * View * Proj`）。左手系の視点の行列と、Reverse-Z の透視投影（near が深度 1、far が深度 0。D-CNV-02）。このまとまりで要るものだけ |
| Asset | `Asset/GltfLoader.h/.cpp` | `SDEngine::Asset::LoadGltf(std::string_view path)` | cgltf で読み（`CGLTF_IMPLEMENTATION` はこの `.cpp` で 1 回だけ定義する）、`Result<GltfScene>` を返す。読み込み時に Z を反転し、巻き順も反転する（D-CNV-01）。CPU のデータだけ（GPU のバッファを作らない） |
| Asset | `Asset/GltfLoader.h` | `GltfScene`、`MeshPrimitive`、`Material` | 頂点（位置、法線、UV）、インデックス、マテリアルの番号、ノードの行列。マテリアルはベースカラーの係数とテクスチャのパス |
| RHI | `RHI/Texture.h/.cpp`（足す） | `Texture::CreateDepthStencil()` | `D32_FLOAT` の深度（D-CNV-02）と DSV。クリアは 0、比較は `GREATER` |
| RenderPipeline | `RenderPipeline/SimpleMeshRenderer.h/.cpp` | `SDEngine::RenderPipeline::SimpleMeshRenderer` | `GltfScene` を GPU のバッファとテクスチャに載せ、カメラ、Directional ライト 1 灯、環境光で描く。頂点とマテリアルは bindless の番号をルート定数で渡す（D-ENG-03）。定数はフレームごとのリングバッファ（D-ENG-09） |
| RenderPipeline | `RenderPipeline/Camera.h` | `SDEngine::RenderPipeline::Camera` | 位置、回転（クォータニオン）、縦の画角、near、far。視点と投影の行列を作る |
| シェーダ | `SimpleLit.hlsl`（置き場所は FR-RHI-02 の「確認したいこと」の 3） | `VSMain`、`PSMain` | `baseColor × (lightColor × max(0, dot(N, L)) + ambient)`。`baseColor` は係数 × テクスチャ |
| Runtime.exe | `main.cpp`（変える） | — | 指定した glTF を読み、簡易描画する |

- Runtime.exe は Scene と RenderPipeline をつなぐ（[project-structure](../../project-structure.md)）。RenderPipeline は Scene を参照しない。
- Sponza は Khronos 版（glTF-Sample-Assets の Sponza）を、セットアップのスクリプトで取得し、Git には入れない（[43_資材](../../仕様書/キャラクター/43_資材.md) §3）。スクリプトは「確認したいこと」の 4。

### 手順

1. `Core/Math.h` を作り、Reverse-Z の投影で near が 1、far が 0 になるテストを先に書く（[02_規約](../../仕様書/基盤/02_規約.md) の CPU テストの対象）。
2. `GltfLoader` を作る。テストの中に書いた小さな glTF（埋め込みのバッファ）で、Z と巻き順の反転を確かめる（下の 1）。
3. Sponza を取得し、読み込みの数を、JSON を直接数えた値と比べるテスト（下の 2）を通す。
4. 深度と `SimpleMeshRenderer` を作り、Lambert の平面のテスト（下の 3）を通す。
5. Sponza を描くテストシーン `test_sponza`（D-TST-05）を画像テストの形で作る。カメラの位置は候補を保存するときに決め、シーンの定義に書く。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Asset/`、`Tests/Runtime.Tests/RenderPipeline/`）

```cpp
// Asset/GltfLoaderTests.cpp
TEST_CASE("glTF is converted to left-handed: Z is negated and the winding is reversed")  // D-CNV-01
{
    // 頂点 (0,0,1)、(1,0,1)、(0,1,1) とインデックス 0,1,2 の三角形を埋め込みの glTF で読み、
    // 位置の Z が -1、インデックスが 0,2,1 になる
}

TEST_CASE("Sponza counts match the values counted directly from the glTF JSON")  // 受け入れ条件 2（L1）
{
    // Sponza が無ければ理由付きで SKIP（PASS にしない。40_検証 §3.5）
    const auto scene = SDEngine::Asset::LoadGltf(SPONZA_PATH);
    REQUIRE(scene.has_value());
    const ExpectedCounts expected = CountFromGltfJson(SPONZA_PATH);  // nlohmann/json で accessor を直接数える
    CHECK(scene->CountMeshes() == expected.meshes);
    CHECK(scene->CountMaterials() == expected.materials);
    CHECK(scene->CountTriangles() == expected.triangles);
    CHECK(scene->ComputeBounds() == expected.bounds);  // POSITION の min / max から。Z の反転を同じようにかける
}

// RenderPipeline/LambertTests.cpp（受け入れ条件 1。GPU で描いて読み戻す）
TEST_CASE("a plane with a known normal and light direction matches the Lambert formula within 2/255")
{
    // 法線 (0,1,0) の平面を真上から描く。光の向きは N・L = 0.5 になる向き、ベースカラーは 1×1 の既知の色のテクスチャ。
    // 期待値 = baseColor × (lightColor × 0.5 + ambient)。平面の内側の全画素が、各チャンネル ±2/255 以内。
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- `CountFromGltfJson` はテストの中に置き、cgltf を使わずに数える（読み込みの処理と同じ間違いをしないため）。数え方は「確認したいこと」の 3。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Lambert の式と ±2/255 | `LambertTests`（GPU で描いて読み戻す。ウィンドウを使わない） | doctest の結果（`Build/test-log.txt`） |
| 2. Sponza の数の完全一致（L1） | `GltfLoaderTests` の「Sponza counts」 | doctest の結果。Sponza が無いときは SKIP の行 |
| 3. Sponza の画像テスト | `test_sponza` をヘッドレス実行と画像比較 CLI（FR-TST-01）で描き、候補と比べる（GPU-Based Validation を有効にする） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` |
| 座標系の変換（D-CNV-01、D-CNV-02） | `GltfLoaderTests` の変換のテスト、`Math` のテスト | doctest の結果 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0`。Runtime.exe の起動 | `Build/test-results.txt`、`Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 受け入れ条件 3 は FR-TST-01 ができるまで確かめられないので、それまでは「実装済み・未検証」のままにする（[development-rules](../../development-rules.md) §2.1）。受け入れ条件 1 を doctest の GPU のテストで判定してよいかは、FR-RHI-02 の「確認したいこと」の 2 と同じ。
- 窓に Sponza が出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- Sponza の読み込みの時間を記録する（[26_Project](../../仕様書/エディタ/26_Project.md) の X-26-B。内部形式を入れるかの判断に使う）。
- Sponza のテクスチャにミップが無いとき、ミップを作るか（作らなくても画像テストは決定的）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **glTF の読み込みと簡易描画を置くライブラリ。** 仕様書は RHI の仕様書にこの要件を置き、[26_Project](../../仕様書/エディタ/26_Project.md) §2 は「cgltf で glTF を読み、描く最小の経路」とし、2 段に分けるのは FR-PRJ-06 とする。[project-structure](../../project-structure.md) では、glTF の読み込みは Asset、何を描くかは RenderPipeline（おすすめ: 読み込みは Asset（CPU のデータだけ）、描画は RenderPipeline に置く。RHI は D3D12 の薄いラッパのまま。FR-PRJ-06 での書き直しが減る）。
2. **簡易ライティングの光の単位と、出力の色空間。** 光の単位は物理単位（D-CNV-04）だが、簡易ライティングは仮のもので、露出とトーンマップはまだ無い（おすすめ: 光の色と強さは単位なしの係数、露出なし。シェーダの線形の値をそのまま `R8G8B8A8_UNORM` に書き、Lambert のテストもその前提で期待値を作る。sRGB への変換はポストプロセスで作る）。
3. **「メッシュ数」と「AABB」の定義。**（おすすめ: メッシュ数は glTF の `meshes` の数、三角形数は全プリミティブのインデックス数 ÷ 3 の合計、AABB はノードの行列をかけたあとのシーン全体の箱（Z を反転したあと）。JSON 側も同じ定義で数える）。
4. **Sponza を取得するスクリプトと置き場所。** スクリプトはまだ無く、置き場所も決まっていない。`Assets/` は Git にそのまま入れる所なので、Git に入れない Sponza とは合わない（おすすめ: `Tools/GetSponza.ps1` を作り、glTF-Sample-Assets の決まったコミットから `Tests/Data/Sponza/` に取得する。そのフォルダを `.gitignore` に足す。無いときは、Sponza を使うテストを理由付きの SKIP にする）。
