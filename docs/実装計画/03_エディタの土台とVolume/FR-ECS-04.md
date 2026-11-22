# FR-ECS-04 ECS から RenderGraph への描画データ受け渡し

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2、§3）、[project-structure](../../project-structure.md) §3（RenderPipeline は Scene を参照せず、Runtime.exe がつなぐ）、決定記録（D-ENG-59）、[cpp-runtime](../../rules/cpp-runtime.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ECS に載せ替える前の Sponza の出力を基準の画像として保存し、載せ替えたあとの出力と比べて一致する（golden の承認を待たずに判定できる）。
2. 許容値は D-TST-04 の「画像テスト」行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。

### 作るファイルとクラス（名前と役割だけ）

メッシュの参照は、Unity と同じく Mesh Filter（`SDEngine::Scene::MeshFilter`。クラス ID 33）の `mesh`（`AssetRef`。`assetType` は Mesh。glTF の中のメッシュは GUID と fileID の組。D-ENG-11、D-CNV-09）で持ち、マテリアルは Mesh Renderer の `materials`（`AssetRef` の並び。FR-INS-05）で持つ（仮 ID D-ECS-10。20_ECS 3.3 節）。`AssetRef` にはパスの欄が無いので、パスでは持たない。そのため、この要件は GUID と .meta（FR-PRJ-05）のあとに作る（実装計画の表の並べ替えが要る。下の「決めたこと」）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/MeshFilter.h` | `SDEngine::Scene::MeshFilter` | `mesh`（`AssetRef`、`ref` の `assetType` は Mesh）だけを持つデータの構造体。`SDENGINE_COMPONENT` で登録し、クラス ID は Unity と同じ 33、`category` は Rendering。型情報の名前は `mesh`、ファイルの名前は `m_Mesh`（D-ENG-59 (C)、D-ENG-61 (7)）。構造体と登録は、表で先にある基本コンポーネントの Inspector 表示（FR-INS-05）が Mesh Renderer と一緒に作る。この要件はそれを読む |
| Runtime.exe | `RenderExtractSystem` の参照の解決 | — | `MeshFilter.mesh` と `MeshRenderer.materials` の GUID を、FR-PRJ-05 の `AssetRegistry` でパスに引き、FR-EDT-14 の前なのでアセットの読み込みは直接行う（FR-EDT-14 で `AssetCache` に替える）。見つからない参照は描かずに警告を 1 回ログに書く |
| RenderPipeline | `RenderScene.h/.cpp` | `SDEngine::RenderPipeline::RenderScene` | 描画用のデータのスナップショット（メッシュとマテリアルの描画項目、ライト、カメラ、Volume）。RenderGraph のパスはこれだけを読み、ECS を直接見ない |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.h/.cpp` | `RenderExtractSystem` | Presentation の段階のシステム（D-ECS-06。C++ のマクロで自己登録）。動く時の区別は「常に」（D-ECS-09。停止中の編集も画面に出す）。ECS から `RenderScene` を作る。Volume のコア（FR-VOL-01）で Runtime.exe が個別に集めていた Volume の入力（`BuildVolumeInputs()`）を、ここへまとめる。コンテナは使い回し、定常状態でヒープを確保しない（NFR-11） |
| RenderPipeline | 既存の描画の入口 | `RenderScene` を受け取る形に替える | glTF メッシュの簡易描画（FR-RHI-06）のパスで直接読んでいた描画を、`RenderScene` から組み立てる |
| テスト | `Tests/Images/test_sponza.png`（D-TST-09） | — | 載せ替える前に、ヘッドレス実行と画像比較 CLI（FR-TST-01）で保存した基準の画像。Git に入れ、マニフェスト（`Tests/Images/manifest.json`）に候補として載せる |
| テスト | `Tests/Scenes/test_sponza.scene`（D-TST-09） | — | ランタイムの glTF のノード構成から、テスト用に 1 度生成して置いたシーンのファイル（YAML。FR-ECS-06）。ノードごとに GameObject と Transform、Mesh Filter、Mesh Renderer を作る。以後はこのシーンを読む |
| テスト | `Tests/Data/Sponza/**/*.meta` | — | Sponza の `.meta` は、エディタの `AssetDatabase`（FR-PRJ-05）で 1 度作り、Git に入れる（`.gitignore` に `!Tests/Data/Sponza/**/*.meta` を足す。本体は今までどおり Git に入れない。D-TST-09）。`.meta` を書くのはエディタだけ（D-ENG-13）で、手では作らない。`Tools/GetSponza.ps1` は `.meta` を消さない |

### 動作検証（受け入れ条件ごと）

Sponza（`Tests/Data/Sponza/`）が無いときは、理由を付けて SKIP にする（D-TST-09）。

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 載せ替え前の基準の画像と一致 | 着手の最初に、今の描画で `test_sponza` を FR-TST-01 の CLI で描いて `Tests/Images/test_sponza.png` に保存する。載せ替えたあと、`Tests/Scenes/test_sponza.scene` を読んで同じ解像度と引数で描き、`--compare` で基準と比べる | `Build/test-results.txt` の L2 の行、基準と出力と差分の画像 |
| 2. 許容値は D-TST-04 の画像テスト行 | 上の比較を平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 で判定する | 同上 |
| （規約）毎フレームのヒープ確保 0 | 「毎フレームのヒープ確保 0」（NFR-11）の `Runtime.exe --count-allocations`（D-EDT-16）で、`RenderExtractSystem` を含むフレームを数える（Release） | `Build/test-results.txt` |

### 先に要るもの

- システムの自己登録と毎フレーム実行（FR-ECS-03）、親子関係と Transform システム（FR-ECS-02）、エディタ側のデータ保持（FR-ECS-06）
- GUID と .meta（FR-PRJ-05。メッシュとマテリアルの参照を GUID で引く）、基本コンポーネントの Inspector 表示（FR-INS-05。Mesh Filter と Mesh Renderer）
- glTF メッシュの簡易描画（FR-RHI-06）、glTF・テクスチャのインポータ（FR-PRJ-06）、Render Graph のパス登録（FR-RG-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）
- Volume のコア（FR-VOL-01。取り出し対象の Volume）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. （2026-11-23 に置き換えた）メッシュとマテリアルの参照は、初めから GUID（`AssetRef`）で持つ。下の「決めたこと（2026-11-23）」の 1。
2. 基準の画像の置き場所: `Tests/` の下に置いて Git に入れる。置き場所は D-TST-09 の候補の画像の場所（`Tests/Images/test_sponza.png`）。
3. 載せ替えたあとの `test_sponza`: シーンのファイル（YAML）を、ランタイムの glTF のノード構成からテスト用に 1 度生成して置き（`Tests/Scenes/test_sponza.scene`。D-TST-09）、以後はそのシーンを読む。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. メッシュの参照は、Unity と同じく Mesh Filter のコンポーネント（`MeshFilter`、クラス ID 33、フィールド `mesh: AssetRef`、`assetType` は Mesh）に持ち、Mesh Renderer は `enabled` と `materials` だけにする（仮 ID D-ECS-10）。`AssetRef{guid, file_id}`（FR-ECS-05 の実装）にはパスの欄が無いので、D-VOL-11 のパスの扱いをメッシュとマテリアルには使わない。
2. そのため、この要件を GUID と .meta（FR-PRJ-05）のあとに動かす（今の表は FR-ECS-04、FR-PRJ-01、FR-PRJ-05 の順。FR-PRJ-05 の直後に移す。間の 2 つはこの要件に頼っていない）。
3. Sponza の `.meta` は、エディタの `AssetDatabase` で 1 度作って Git に入れ、`test_sponza.scene` の GUID と合わせる（D-ENG-13 のとおりエディタが書く）。
4. ワールド行列は FR-ECS-02 の `LocalToWorld`（DirectXMath の `XMFLOAT4X4`）から、FR-RHI-06 の `Matrix4x4`（`Core/Math.h`）に移して `RenderScene` に入れる。
