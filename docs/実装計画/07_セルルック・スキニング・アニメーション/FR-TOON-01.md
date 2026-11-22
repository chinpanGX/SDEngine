# FR-TOON-01 VRM 1.0 の読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 の S-11 の表）、D-TOON-01、D-CNV-01（Z の反転）、Q-TOON-02（VRM 1.0 だけ）、D-ENG-05（cgltf）、D-ENG-53（読み込みは Asset に置き、CPU のデータを返す）、[43_資材](../../仕様書/キャラクター/43_資材.md) §3、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

CPU テスト: MToon の全項目が読め、書かれていない項目は仕様の既定値になる（既定値は下の S-11 の表）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmImporter.h/.cpp` | `SDEngine::Asset::ImportVrm()` | `.vrm`（glTF 2.0 のバイナリ）を cgltf で読み、`VRMC_vrm` と `VRMC_materials_mtoon` の拡張を読む。glTF メッシュの読み込み（FR-RHI-06）を広げて作る（D-TOON-01）。CPU のデータを返し、GPU への転送は RenderPipeline が行う（D-ENG-53）。VRM 0.x は読まず、理由を付けて失敗を返す（Q-TOON-02） |
| Asset | `Asset/Vrm/VrmModel.h` | `SDEngine::Asset::VrmModel` | 読み込んだ結果（メッシュ、MToon マテリアル、ノードの木、Humanoid のボーンの対応、skin） |
| Asset | `Asset/Vrm/MToonMaterialDesc.h/.cpp` | `SDEngine::Asset::MToonMaterialDesc` | S-11 の表の全項目と既定値。書かれていない項目は表の既定値にする。テクスチャごとに `KHR_texture_transform`（offset、scale、rotation、texCoord）も持つ |
| Asset | `Asset/Vrm/VrmImporter.cpp` の中 | — | spring bone、constraint、表情は読み飛ばす（D-TOON-07。[43_資材](../../仕様書/キャラクター/43_資材.md) §3 の注）。`KHR_texture_transform` を使っているテクスチャがあれば、読み込み時にログに記録する |
| Editor.Core | Project のアセットの種類（足す） | — | `.vrm` を VRM のアセットとして一覧に並べる（`t:VRM`。[26_Project](../../仕様書/エディタ/26_Project.md) §3.5） |
| テスト | `Tests/Runtime.Tests/Asset/VrmImporterTests.cpp` | — | 同梱のモデルで MToon の全項目を確かめる。既定値は、テストの中で MToon の拡張の項目を省いた最小の glTF の JSON を組み立てて読む（ファイルは足さない） |

- 座標は読み込み時に Z を反転し、巻き順も反転する（D-CNV-01）。逆バインド行列の変換はスキニング（FR-TOON-05）で扱う。
- MToon の UV アニメーションの項目は読むだけにし、描画には使わない（Q-TOON-03）。
- `KHR_texture_transform` は、MToon のシェーディング（FR-TOON-02）でテクスチャを引くときに使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| MToon の全項目が読める | 同梱の `Assets/Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm` の 13 個のマテリアルを読み、S-11 の表の全項目の値を、ファイルの JSON から直接取った値と比べる（L1） | `Build/test-results.txt` の該当行 |
| 書かれていない項目は既定値になる | テストの中で組み立てた、MToon の拡張の項目を省いた最小の glTF の JSON を読み、S-11 の表の既定値になることを確かめる（L1） | `Build/test-results.txt` の該当行 |
| （補助）`KHR_texture_transform` | 最小の glTF の JSON に `KHR_texture_transform` を付けて読み、値が入ることを確かめる（L1） | `Build/test-results.txt` の該当行 |
| （補助）Project に並ぶ | Project の ViewModel テストで、`.vrm` が VRM の種類で並ぶことを確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- 同梱のキャラクターのモデル（`Assets/Characters/` の VRM）。ファイルはすでにその場所にある（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.1。FR-AST-01 の作業の計画で 2026-11-22 に確かめた）。表で後ろの資材の同梱（FR-AST-01）は、置き場所の検査スクリプトを作るもので、この要件の前提ではない（D-PH-14）
- glTF メッシュの簡易描画（FR-RHI-06）、glTF・テクスチャのインポータ（FR-PRJ-06）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、GUID と .meta（FR-PRJ-05）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 既定値を確かめるテストでは、テストの中で MToon の拡張の項目を省いた最小の glTF の JSON を組み立てて読む（ファイルは足さない）。
2. MToon のテクスチャの `KHR_texture_transform` は、読んでマテリアルのデータに持ち、描画で使う。同梱のモデルで使われているかを読み込み時に記録する。
