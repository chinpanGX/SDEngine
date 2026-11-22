# FR-ANIM-01 アニメーションクリップの読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、Q-ANIM-01（`.vrma`）、Q-ANIM-02（補間）、D-AST-04、D-ENG-53（`.vrma` は GUID と .meta の対象で `t:AnimationClip`。読み込みは Asset）、[43_資材](../../仕様書/キャラクター/43_資材.md) §3（歩行の `.vrma` の中身）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

CPU テスト: ボーンごとのキーフレームが読める

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmaImporter.h/.cpp` | `SDEngine::Asset::ImportVrma()` | `.vrma`（VRM Animation。glTF のバイナリ）を cgltf で読み、`VRMC_vrm_animation` の Humanoid のボーンの対応と、glTF の animation のチャンネルを読む。座標は Z を反転する（D-CNV-01）。CPU のデータを返す（D-ENG-53） |
| Asset | `Asset/Vrm/AnimationClip.h` | `SDEngine::Asset::AnimationClip` | ボーンごとのキーフレーム（時刻、回転、移動）と、レストの姿勢。補間は位置が線形、回転が球面線形（Q-ANIM-02）。STEP と CUBICSPLINE は読まず、理由を付けて失敗を返す |
| Editor.Core | Project のアセットの種類（足す） | — | `.vrma` を AnimationClip のアセットとして一覧に並べ、検索の `t:AnimationClip` で当たるようにする（[26_Project](../../仕様書/エディタ/26_Project.md) §3.5、D-ENG-53）。`.meta` は GUID と .meta（FR-PRJ-05）の仕組みで作る |
| テスト | `Tests/Runtime.Tests/Asset/VrmaImporterTests.cpp` | — | 歩行の `.vrma` のボーンごとのキーフレームを確かめる |

- アイドルの `.vrma` は、このまとまりに着手する前に別の作業として置く（FR-AST-01 の「アイドルの用意」）。置いてあれば、同じテストで読めることも確かめる。
- Animator の Clips（FR-ANIM-02）は、`.vrma` を GUID のアセット参照で持つ。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ボーンごとのキーフレームが読める | `Assets/Motions/Walk/walk_normal_002.vrma` を読み、ボーンごとのキーの数（31 個）、時刻の範囲（0〜1.0 秒）、補間（LINEAR）と、いくつかのキーの値を、ファイルの JSON とバイナリから直接取った値と比べる（L1。[43_資材](../../仕様書/キャラクター/43_資材.md) §3 の確認済みの値） | `Build/test-results.txt` の該当行 |
| （補助）Project に並ぶ | Project の ViewModel テストで、`.vrma` が AnimationClip の種類で並び、`t:AnimationClip` で当たり、`.meta` ができることを確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- 同梱の歩行の `.vrma`（`Assets/Motions/Walk/`）。ファイルはすでにその場所にある（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.1。FR-AST-01 の作業の計画で 2026-11-22 に確かめた）。表で後ろの資材の同梱（FR-AST-01）は、置き場所の検査スクリプトを作るもので、この要件の前提ではない（D-PH-14）
- VRM 1.0 の読み込み（FR-TOON-01。cgltf の読み込みと Humanoid のボーンの対応を共有する）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、GUID と .meta（FR-PRJ-05）、Project の検索（FR-PRJ-07）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `.vrma` は GUID と .meta（FR-PRJ-05）の対象に入れ、検索の種類名は Unity と同じ `t:AnimationClip` にする（D-ENG-53 で決まり、26_Project は直してある）。
