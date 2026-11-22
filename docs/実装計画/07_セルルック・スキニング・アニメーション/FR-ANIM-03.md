# FR-ANIM-03 アニメーション中のスキニング実行

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、Q-ANIM-05（前フレームの変形後の頂点をモーションベクトルに使う）、D-RND-01 のパス 0（アニメーション中は毎フレーム）とパス 9（MV は前フレームの変形後の頂点から書く）、D-RND-10（アウトラインも MV を書く）、D-TST-09、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Skinning/SkinningPass.cpp`（足す） | — | アニメーション中は毎フレーム変形する（D-RND-01 のパス 0） |
| RenderPipeline | `RenderPipeline/Skinning/SkinnedVertexHistory.h/.cpp` | `SDEngine::RenderPipeline::SkinnedVertexHistory` | 変形後の頂点バッファを 2 本持ち、毎フレーム入れ替えて、前フレームの位置を残す（Q-ANIM-05） |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.cpp`、`ToonOutlinePass.cpp`（足す） | — | 前フレームの変形後の頂点から、GBuffer と同じ形式のモーションベクトルを書く（D-RND-01 のパス 9。アウトラインのパス 10 も同じ。D-RND-10） |
| Scene | `Scene/Systems/SkinningPoseSystem.cpp`（足す） | — | Animator（FR-ANIM-02）がボーンを動かしたフレームでは、毎フレーム変形を求める |
| シェーダ | `Runtime/Shaders/MToon.hlsl`、`Runtime/Shaders/MToonOutline.hlsl`（足す） | — | 前フレームの位置を読んでモーションベクトルを出す |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinnedVertexHistoryTests.cpp` | — | 2 フレーム続けて変形したとき、前フレームのバッファが 1 つ前の姿勢の変形結果になることを確かめる |

- モーションベクトルを使う TAA と Motion Blur は「TAA と画面空間エフェクト」で作る（要件の本文）。この要件では、前フレームの頂点を持ち、モーションベクトルを書くところまでを「検証済み」の対象にする。
- 静止中（ポーズが変わらないとき）は、スキニング（FR-TOON-05）のとおり変形しない。そのときの前フレームの位置は今の位置と同じにし、モーションベクトルは 0 になる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 画像テスト | ヘッドレス実行（FR-TST-01）で、`test_animation_pose` の配置を歩行の t = 0.5 秒と、その 1 フレーム後の 2 つの続いた時刻で描き（`--animation-time`。FR-ANIM-02）、2 枚目の Scene Color と Motion Vectors の両方を候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）前フレームの頂点 | `SkinnedVertexHistoryTests.cpp`（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt` |

### 先に要るもの

- Animator コンポーネントとボーン更新（FR-ANIM-02）、スキニング（glTF の skin 変形）（FR-TOON-05）
- トゥーンの描画経路とアルファ（FR-TOON-03。パス 9 のモーションベクトル）、トゥーンのアウトライン（FR-TOON-04。パス 10）
- Deferred 描画の骨格（FR-RND-01。モーションベクトルの形式）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 画像テストは、`test_animation_pose` の配置で、歩行の 2 つの続いた時刻（t = 0.5 秒と、その 1 フレーム後）を描き、2 枚目の Scene Color と Motion Vectors の両方を候補として保存する（MV の画像は、TAA の前に動きを確かめる手段になる）。
2. まとまりのファイルの補足「一部は TAA と画面空間エフェクトのときに作る」は、TAA と Motion Blur がモーションベクトルを使う部分だけと読む。この要件では、モーションベクトルを書くところまでを「検証済み」の対象にする。
