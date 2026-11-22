# FR-PLC-03 内蔵プリミティブ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [28_配置](../../仕様書/エディタ/28_配置.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[28_配置](../../仕様書/エディタ/28_配置.md) §2、3.4 節）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節（C# 側の生成）、決定記録（D-ENG-59）、[cpp-runtime](../../rules/cpp-runtime.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. L1: Cube、Sphere、Plane の頂点数、AABB、法線の向きが、CPU で作った期待値と 1e-5 以内。
2. 画像テスト。
3. 画像の正解は、すべて作り終えたあとにまとめて承認する（D-PH-09）。

### 作るファイルとクラス（名前と役割だけ）

内蔵のアセット（プリミティブと既定のマテリアル）は、1 つの固定 GUID と、アセットごとの fileID で指す。固定の GUID は C++ の 1 か所で定義し、型情報と同じ生成の仕組みで C# の定数にする（28 の 3.4 節、U-14。仮 ID D-EDT-25）: `Runtime.exe --emit-protocol` が `schema.json` の `builtinAssets` の節（GUID と、アセットごとの名前、種類、fileID）に書き出し、`Tools/ProtocolGen` が `Editor/Editor.Core/Protocol/Generated/BuiltinAssets.g.cs` を作る。生成物はリポジトリに置き、`Tools/sd.ps1 protocol` で書き直し、手で直さない。ビルドの後工程の書き出しと L1 で比べる（D-EDT-20）。内蔵アセットにはファイルが無いので、固定 GUID は `BuiltinAssets` の表で直接解決し、`.meta` を使わない。

大きさは Unity と同じ: Cube は 1 m の立方体で面ごとに頂点を分けて 24 頂点、Sphere は直径 1 m で経度 24 × 緯度 16 の UV 球（頂点 (24 + 1) × (16 + 1) = 425、三角形 24 × (2 × 16 − 2) = 720。D-EDT-18）、Plane は 10 m × 10 m で 11 × 11 頂点。既定のマテリアルは、glTF メッシュの簡易描画（FR-RHI-06）の描き方で白の基底色にし、Deferred 描画の骨格（FR-RND-01）で Lit の既定のマテリアルに替える（画像の候補は、そのときに作り直す）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Asset | `BuiltinAssets.h/.cpp` | `SDEngine::Asset::BuiltinAssets` | 内蔵アセットの固定 GUID と fileID の定義（C++ の 1 か所）と、GUID と fileID から内蔵アセットを引く表 |
| Core | `Core/Reflection/SchemaWriter.cpp`（FR-EDT-02 で作ったもの。足す） | `builtinAssets` の節 | `BuiltinAssets` の表を `schema.json` に書く。Core は Asset を参照しないので、表は Runtime.exe の `--emit-protocol` の処理で `SchemaWriter` に渡す（[project-structure](../../project-structure.md)） |
| ツール | `Tools/ProtocolGen/ProtocolGenerator.cs`（足す） | `BuiltinAssets.g.cs` の生成 | `builtinAssets` の節から、GUID と、アセットごとの `AssetRef`（GUID と fileID）の定数を持つ静的クラスを作る |
| Asset | `BuiltinPrimitives.h/.cpp` | `CreateCubeMesh()`、`CreateSphereMesh()`、`CreatePlaneMesh()` | CPU のメッシュの中間データ（頂点、法線、UV、インデックス）を作る。GPU への転送は RenderPipeline が行う（D-ENG-53） |
| RenderPipeline | 内蔵のメッシュと既定のマテリアルの GPU リソース | — | 固定 GUID の参照を `BuiltinAssets` の表で解決して描く（描画データの取り出し、FR-ECS-04 の経路）。既定のマテリアルは白の基底色 |
| Editor.Core | `Protocol/Generated/BuiltinAssets.g.cs` | 生成物 | Hierarchy の作成メニュー（FR-HIE-03）の 3D Object が Mesh Filter の `mesh`（FR-ECS-04。仮 ID D-ECS-10）と Mesh Renderer の `materials` に入れる GUID と fileID。手で直さない |
| Runtime.Tests | `Asset/BuiltinPrimitivesTests.cpp` | doctest | 受け入れ条件 1 |
| テストシーン | `Tests/Scenes/test_primitives.scene`（D-TST-09） | — | 3 種を並べたシーン。受け入れ条件 2 の画像テスト |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 頂点数、AABB、法線の向き | `BuiltinPrimitivesTests`: 3 種それぞれの頂点数、AABB、各面の法線を、CPU で別に計算した期待値と 1e-5 以内で比べる | `Build/test-log.txt` の doctest の結果 |
| 2. 画像テスト | ヘッドレス実行と画像比較 CLI（FR-TST-01）で 3 種を並べたシーンを描き、候補の画像（`Tests/Images/`）と D-TST-04 の許容値で比べる | `Build/test-results.txt` の L2 の行、出力と差分の画像 |
| 3. 正解はまとめて承認 | 新しい候補の画像を保存し、最後の人の確認に回す（D-PH-09） | 候補の画像と、最後の人の確認の記録 |
| （補助）生成物が最新 | FR-EDT-02 の生成物の L1 で、ビルドの後工程の書き出し（`Build/` の下）= リポジトリの `schema.json` と `BuiltinAssets.g.cs`（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の型情報の節。D-EDT-20） | `Build/test-results.txt` |

### 先に要るもの

- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- 型情報の書き出しと Inspector 生成（FR-EDT-02。C# への生成の仕組み）。GUID と fileID で指す規則は [02_規約](../../仕様書/基盤/02_規約.md) §3.3
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 形と大きさ: Unity と同じ大きさ（Cube は 1 m の立方体で面ごとに頂点を分けて 24 頂点、Sphere は直径 1 m、Plane は 10 m × 10 m で 11 × 11 頂点）。Sphere は経度 24 × 緯度 16 の UV 球にする。UV の継ぎ目と極で頂点を分けて 425 頂点、極の行は三角形を 1 つずつにして 720 三角形（D-EDT-18）。
2. 既定のマテリアル: このまとまりでは FR-RHI-06 の描き方で白の基底色にし、FR-RND-01 で Lit の既定のマテリアルに替える（画像の候補は、そのときに作り直す）。
3. 作る順番: D-PH-14 の並べ替えで FR-HIE-03 の前に来た。内蔵アセットにはファイルが無いので、固定 GUID は GUID と .meta（FR-PRJ-05）があっても `BuiltinAssets` の表で直接解決し、`.meta` を使わない。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 内蔵アセットの GUID を C# に渡す時点は、型情報の生成物と同じにする（`schema.json` の `builtinAssets` → `ProtocolGen` → リポジトリの `BuiltinAssets.g.cs`。`Tools/sd.ps1 protocol` で書き直し、L1 で比べる。D-EDT-20。仮 ID D-EDT-25。28 の 3.4 節を直した）。「ビルド時に C# に生成」は使わない。
2. 内蔵のメッシュは Mesh Filter の `mesh`、既定のマテリアルは Mesh Renderer の `materials` で指す（仮 ID D-ECS-10）。
