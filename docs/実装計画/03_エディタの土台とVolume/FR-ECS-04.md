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

Mesh Renderer のメッシュとマテリアルの参照は、GUID と .meta（FR-PRJ-05）まではファイルのパス（サブアセットはパスと fileID）で持ち、FR-PRJ-05 で GUID に替える（D-VOL-11 と同じ。表記は D-CNV-09）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderScene.h/.cpp` | `SDEngine::RenderPipeline::RenderScene` | 描画用のデータのスナップショット（メッシュとマテリアルの描画項目、ライト、カメラ、Volume）。RenderGraph のパスはこれだけを読み、ECS を直接見ない |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.h/.cpp` | `RenderExtractSystem` | Presentation の段階のシステム（D-ECS-06。C++ のマクロで自己登録）。動く時の区別は「常に」（D-ECS-09。停止中の編集も画面に出す）。ECS から `RenderScene` を作る。Volume のコア（FR-VOL-01）で Runtime.exe が個別に集めていた Volume の入力（`BuildVolumeInputs()`）を、ここへまとめる。コンテナは使い回し、定常状態でヒープを確保しない（NFR-11） |
| RenderPipeline | 既存の描画の入口 | `RenderScene` を受け取る形に替える | glTF メッシュの簡易描画（FR-RHI-06）のパスで直接読んでいた描画を、`RenderScene` から組み立てる |
| テスト | `Tests/Images/test_sponza.png`（D-TST-09） | — | 載せ替える前に、ヘッドレス実行と画像比較 CLI（FR-TST-01）で保存した基準の画像。Git に入れ、マニフェスト（`Tests/Images/manifest.json`）に候補として載せる |
| テスト | `Tests/Scenes/test_sponza.scene`（D-TST-09） | — | ランタイムの glTF のノード構成から、テスト用に 1 度生成して置いたシーンのファイル（YAML。FR-ECS-06）。以後はこのシーンを読む |

### 動作検証（受け入れ条件ごと）

Sponza（`Tests/Data/Sponza/`）が無いときは、理由を付けて SKIP にする（D-TST-09）。

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 載せ替え前の基準の画像と一致 | 着手の最初に、今の描画で `test_sponza` を FR-TST-01 の CLI で描いて `Tests/Images/test_sponza.png` に保存する。載せ替えたあと、`Tests/Scenes/test_sponza.scene` を読んで同じ解像度と引数で描き、`--compare` で基準と比べる | `Build/test-results.txt` の L2 の行、基準と出力と差分の画像 |
| 2. 許容値は D-TST-04 の画像テスト行 | 上の比較を平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 で判定する | 同上 |
| （規約）毎フレームのヒープ確保 0 | 「毎フレームのヒープ確保 0」（NFR-11）の `Runtime.exe --count-allocations`（D-EDT-16）で、`RenderExtractSystem` を含むフレームを数える（Release） | `Build/test-results.txt` |

### 先に要るもの

- システムの自己登録と毎フレーム実行（FR-ECS-03）、親子関係と Transform システム（FR-ECS-02）、エディタ側のデータ保持（FR-ECS-06）
- glTF メッシュの簡易描画（FR-RHI-06）、glTF・テクスチャのインポータ（FR-PRJ-06）、Render Graph のパス登録（FR-RG-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）
- Volume のコア（FR-VOL-01。取り出し対象の Volume）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. FR-PRJ-05 より前の Mesh Renderer の参照: エディタの土台にほかの決まりが無いので、D-VOL-11 と同じく FR-PRJ-05 まではパスで持ち、FR-PRJ-05 で GUID に替える。
2. 基準の画像の置き場所: `Tests/` の下に置いて Git に入れる。置き場所は D-TST-09 の候補の画像の場所（`Tests/Images/test_sponza.png`）。
3. 載せ替えたあとの `test_sponza`: シーンのファイル（YAML）を、ランタイムの glTF のノード構成からテスト用に 1 度生成して置き（`Tests/Scenes/test_sponza.scene`。D-TST-09）、以後はそのシーンを読む。
