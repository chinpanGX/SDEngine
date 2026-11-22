# FR-SV-02 ビューポート内オーバーレイ表示

| 項目 | 内容 |
|---|---|
| まとまり | [05 Volume のあとに作るエディタの機能](../05_Volumeのあとに作るエディタの機能.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05）、[12_描画](../../仕様書/描画/12_描画.md) のパス構成（D-RND-01 の 16「Editor Overlay」、17「ImGui（ビューポート内）」）、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. オーバーレイ込みの画像テスト（固定サイズ）。
2. 選択アウトラインは、輪郭の外側 1 画素が指定色。
3. Stats の文字は画像で見ず、Stats の値の取得を統合テストで確かめる。

### 作るファイルとクラス（名前と役割だけ）

ビューポート内は Dear ImGui と ImGuizmo をエンジン側で使う（D-ENG-08）。RenderPipeline は Scene を参照しないので、ECS からの取り出しは描画データの取り出し（FR-ECS-04）の `RenderScene` に載せる。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `EditorOverlay/GridRenderer.h/.cpp` | `GridRenderer` | グリッド。Gizmos メニュー（FR-SV-06）で切り替える |
| RenderPipeline | `EditorOverlay/IconRenderer.h/.cpp` | `IconRenderer` | ライト・カメラ・Volume のアイコン。Gizmos メニューで切り替える |
| RenderPipeline | `EditorOverlay/SelectionOutlinePass.h/.cpp` | `SelectionOutlinePass` | 選んだエンティティの輪郭の外側 1 画素を指定色で塗る |
| RenderPipeline | `ImGui/StatsOverlay.h/.cpp` | `StatsOverlay` | Stats（FPS、CPU / GPU 時間）の窓。値は Display Stats（FR-DBG-02）と同じ取得元から読む |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | アイコンと選択の取り出し | ライト、カメラ、Volume の位置と選択の状態を `RenderScene` に足す |
| テストシーン | オーバーレイ用のシーン | — | ライト、カメラ、Volume、選んだ物を 1 つずつ、カメラ固定、固定サイズ |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. オーバーレイ込みの画像テスト | ヘッドレス実行と画像比較 CLI（FR-TST-01）で、オーバーレイを描く指定を付けて固定サイズで描き、候補の画像と D-TST-04 の許容値で比べる（golden の承認は最後の人の確認） | `Build/test-results.txt` の L2 の行、出力と差分の画像 |
| 2. 輪郭の外側 1 画素が指定色 | 上の出力で、選んだ物の輪郭の外側 1 画素の位置（ID バッファから計算）が指定色であることを画素で調べる | 同上 |
| 3. Stats の値の取得 | 統合テスト（L2-i）で Runtime.exe を起動し、Stats の値（FPS、CPU / GPU 時間）を取得して、0 より大きい有限の値が返る | `Build/test-log.txt` の xUnit の結果 |
| （規約）Debug Layer のエラーと警告が 0 | 上の実行で数える（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- ランタイム画像の Scene View 表示（FR-SV-01）、移動・回転・拡大ギズモ（FR-SV-05）、Gizmos メニューの表示切替（FR-SV-06）、クリック選択（ID バッファ）（FR-SV-04）
- Display Stats（FR-DBG-02）、Local Volume のギズモ（FR-SV-07。ヘッドレスでエディタ用の表示を描く指定）
- このあとに、クリック選択（FR-SV-04）のアイコンをクリックで選ぶ部分を足す（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2 の前後の関係）

### 確認したいこと（決まるまで作業の計画に書かない）

1. 選択アウトラインの「指定色」と、そのほかの色。おすすめ: Unity の Scene View の選択の色（オレンジ）に近い色を 1 つ決め、テーマとは別にランタイム側の定数として持つ。値は利用者が決める。
2. アイコンの画像。おすすめ: エディタと同じアイコンセット（Material Symbols。Q-EDT-10）からテクスチャを作り、画面上で一定の大きさで描く。
3. グリッドの間隔と範囲。おすすめ: Unity と同じく、y = 0 の XZ 平面に 1 m 間隔で描き、遠くで薄くする。
4. 統合テストで Stats の値を取る方法。おすすめ: Display Stats（FR-DBG-02）のパネルの値（`DebugSubscribe` と `DebugValues`）を使い、新しいメッセージを作らない。
