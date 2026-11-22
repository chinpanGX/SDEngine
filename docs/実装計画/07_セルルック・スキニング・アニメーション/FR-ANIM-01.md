# FR-ANIM-01 アニメーションクリップの読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、Q-ANIM-01（`.vrma`）、Q-ANIM-02（補間）、D-AST-04、[43_資材](../../仕様書/キャラクター/43_資材.md) §3（歩行の `.vrma` の中身）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

CPU テスト: ボーンごとのキーフレームが読める

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmaImporter.h/.cpp` | `SDEngine::Asset::ImportVrma()` | `.vrma`（VRM Animation。glTF のバイナリ）を cgltf で読み、`VRMC_vrm_animation` の Humanoid のボーンの対応と、glTF の animation のチャンネルを読む。座標は Z を反転する（D-CNV-01） |
| Asset | `Asset/Vrm/AnimationClip.h` | `SDEngine::Asset::AnimationClip` | ボーンごとのキーフレーム（時刻、回転、移動）と、レストの姿勢。補間は位置が線形、回転が球面線形（Q-ANIM-02）。STEP と CUBICSPLINE は読まず、理由を付けて失敗を返す |
| Editor.Core | Project のアセットの種類（足す） | — | `.vrma` をアセットとして一覧に並べる |
| テスト | `Tests/Runtime.Tests/Asset/VrmaImporterTests.cpp` | — | 歩行の `.vrma` のボーンごとのキーフレームを確かめる |

- アイドルの `.vrma` は、資材の同梱（FR-AST-01）で置かれたあとにテストの対象に足す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ボーンごとのキーフレームが読める | `Assets/Motions/Walk/walk_normal_002.vrma` を読み、ボーンごとのキーの数（31 個）、時刻の範囲（0〜1.0 秒）、補間（LINEAR）と、いくつかのキーの値を、ファイルの JSON とバイナリから直接取った値と比べる（L1。[43_資材](../../仕様書/キャラクター/43_資材.md) §3 の確認済みの値） | `Build/test-results.txt` の該当行 |
| （補助）Project に並ぶ | Project の ViewModel テストで、`.vrma` がアセットとして並ぶことを確かめる（L1） | `Build/test-results.txt` の該当行 |

### 先に要るもの

- 資材の同梱（FR-AST-01。歩行の `.vrma`）
- VRM 1.0 の読み込み（FR-TOON-01。cgltf の読み込みと Humanoid のボーンの対応を共有する）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、GUID と .meta（FR-PRJ-05）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`.vrma` を GUID と `.meta` の対象と、Project の検索の種類に入れるか。** 「GUID と .meta」（FR-PRJ-05）の対象の一覧と、検索の `t:` の種類名（[26_Project](../../仕様書/エディタ/26_Project.md) §3.5）に `.vrma` が無い。一方で、Animator の Clips（FR-ANIM-02）は `.vrma` をアセット参照で持つので、GUID が要る。おすすめ: `.vrma` を FR-PRJ-05 の対象に足し、種類名は Unity と同じ `t:AnimationClip` にする。26_Project を先に直す。
