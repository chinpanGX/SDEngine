# FR-ECS-04 ECS から RenderGraph への描画データ受け渡し

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [20_ECS](../../仕様書/基盤/20_ECS.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[20_ECS](../../仕様書/基盤/20_ECS.md) §2、§3）、[project-structure](../../project-structure.md) §3（RenderPipeline は Scene を参照せず、Runtime.exe がつなぐ）、決定記録、[cpp-runtime](../../rules/cpp-runtime.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. ECS に載せ替える前の Sponza の出力を基準の画像として保存し、載せ替えたあとの出力と比べて一致する（golden の承認を待たずに判定できる）。
2. 許容値は D-TST-04 の「画像テスト」行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderScene.h/.cpp` | `SDEngine::RenderPipeline::RenderScene` | 描画用のデータのスナップショット（メッシュとマテリアルの描画項目、ライト、カメラ、Volume）。RenderGraph のパスはこれだけを読み、ECS を直接見ない |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.h/.cpp` | `RenderExtractSystem` | Presentation の段階のシステム（D-ECS-06。C++ のマクロで自己登録）。ECS から `RenderScene` を作る。Volume のコアと Inspector のまとまりで Runtime.exe が個別に集めていた Volume の入力とギズモの入力も、ここへまとめる。コンテナは使い回し、定常状態でヒープを確保しない（NFR-11） |
| RenderPipeline | 既存の描画の入口 | `RenderScene` を受け取る形に替える | glTF メッシュの簡易描画（FR-RHI-06）のパスで直接読んでいた描画を、`RenderScene` から組み立てる |
| テスト | `test_sponza` の基準の画像 | — | 載せ替える前に、ヘッドレス実行と画像比較 CLI（FR-TST-01）で保存する（置き場所は確認したいこと 2） |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 載せ替え前の基準の画像と一致 | 着手の最初に、今の描画で `test_sponza` を FR-TST-01 の CLI で描いて基準の画像を保存する。載せ替えたあと、同じ解像度と引数で描き、基準と比べる | `Build/test-results.txt` の L2 の行、基準と出力と差分の画像 |
| 2. 許容値は D-TST-04 の画像テスト行 | 上の比較を平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 で判定する | 同上 |
| （規約）毎フレームのヒープ確保 0 | 「毎フレームのヒープ確保 0」（NFR-11）のテストに `RenderExtractSystem` を含める（Release） | `Build/test-results.txt` |

### 先に要るもの

- システムの自己登録と毎フレーム実行（FR-ECS-03）、親子関係と Transform システム（FR-ECS-02）、エディタ側のデータ保持（FR-ECS-06）
- glTF メッシュの簡易描画（FR-RHI-06）、glTF・テクスチャのインポータ（FR-PRJ-06）、Render Graph のパス登録（FR-RG-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）
- Volume のコア（FR-VOL-01。取り出し対象の Volume）

### 確認したいこと（決まるまで作業の計画に書かない）

1. GUID と .meta（FR-PRJ-05）より前の、Mesh Renderer のメッシュとマテリアルの参照の持ち方。おすすめ: エディタの土台で決めた持ち方に合わせる。決めていなければ、D-VOL-11 と同じく FR-PRJ-05 まではパスで持ち、FR-PRJ-05 で GUID に替える。
2. 基準の画像の置き場所。`Build/` は Git に入れないので、作り直すと消える。おすすめ: `Tests/` の下に置いて Git に入れる（golden の画像は Git に入れてよい。[40_検証](../../仕様書/品質/40_検証.md) §3.8）。
3. 載せ替えたあとの `test_sponza` を、ECS のエンティティとしてどう作るか（Sponza のノード階層をエンティティにする処理は、モデルのドラッグ配置（FR-PLC-02）の問い合わせ `QueryNodeTree` と重なる）。おすすめ: シーンの JSON を、ランタイムの glTF のノード構成からテスト用に 1 度生成して置き、以後はそのシーンを読む。
