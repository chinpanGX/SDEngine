# FR-SV-02 ビューポート内オーバーレイ表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05）、[12_描画](../../仕様書/描画/12_描画.md) のパス構成（D-RND-01 の 16「Editor Overlay」、17「ImGui（ビューポート内）」）、決定記録（D-ENG-59）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. オーバーレイ込みの画像テスト（固定サイズ）。
2. 選択アウトラインは、輪郭の外側 1 画素が指定色。
3. Stats の文字は画像で見ず、Stats の値の取得を統合テストで確かめる。

### 作るファイルとクラス（名前と役割だけ）

ビューポート内は Dear ImGui と ImGuizmo をエンジン側で使う（D-ENG-08。`.cpp` は RenderPipeline でビルドする。D-ENG-52）。RenderPipeline は Scene を参照しないので、ECS からの取り出しは描画データの取り出し（FR-ECS-04）の `RenderScene` に載せる。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `EditorOverlay/GridRenderer.h/.cpp` | `GridRenderer` | グリッド。Unity と同じく y = 0 の XZ 平面に 1 m 間隔で描き、遠くで薄くする |
| RenderPipeline | `EditorOverlay/IconRenderer.h/.cpp` | `IconRenderer` | ライト・カメラ・Volume のアイコン。エディタと同じアイコンのフォント（`Editor/Editor/Fonts/MaterialSymbolsOutlined.ttf`。FR-EDT-05 で同梱。Q-EDT-10）を、実行時に ImGui のフォントの atlas に読み込み、その字形（Light は lightbulb U+E0F0、Camera は videocam U+E04B、Volume は tune U+E429）を画面上で一定の大きさ（20 画素）で描く。画像のファイルは作らない。フォントが無いときは警告を書き、字形の代わりに小さな四角を描く（決めたこと（D-PH-37）の 1） |
| Runtime.exe | `Runtime.vcxproj`（変える） | — | ビルドで `Editor/Editor/Fonts/MaterialSymbolsOutlined.ttf` を Runtime.exe の出力の `Fonts/` に写す。リポジトリには 1 つだけ置く |
| RenderPipeline | `EditorOverlay/SelectionOutlinePass.h/.cpp` | `SelectionOutlinePass` | 選んだエンティティだけを描いたマスクから、輪郭の外側 1 画素を指定色で塗る |
| RenderPipeline | `EditorOverlay/EditorOverlayColors.h` | 色の定数 | 選択アウトラインなどの色。テーマとは別に、ランタイム側の定数 1 か所に持つ。値は sRGB の 8 bit で持ち、描く先の形式に合わせて変換する（決めたこと 1） |
| RenderPipeline | `ImGui/StatsOverlay.h/.cpp` | `StatsOverlay` | Stats（FPS、CPU / GPU 時間）の窓。値は Display Stats（FR-DBG-02）と同じ取得元から読む |
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | アイコンと選択の取り出し | ライト、カメラ、Volume の位置と選択の状態（`SetSelection`。FR-EDT-03）を `RenderScene` に足す |
| Runtime.exe | ヘッドレス実行の引数 | `--editor-overlay` | ヘッドレス実行と画像比較 CLI（FR-TST-01）で、エディタ用の表示（Editor Overlay と ImGui）を描く。選択アウトラインを描くエンティティの GUID を値で渡せる。Local Volume のギズモ（FR-SV-07）の画像テストも使う |
| テストシーン | `Tests/Scenes/test_overlay.scene`（D-TST-09） | — | ライト、カメラ、Volume、選んだ物を 1 つずつ、カメラ固定、固定サイズ |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. オーバーレイ込みの画像テスト | ヘッドレス実行と画像比較 CLI（FR-TST-01）で、`--editor-overlay` を付けて固定サイズで描き、候補の画像（`Tests/Images/`）と D-TST-04 の許容値で比べる（golden の承認は最後の人の確認） | `Build/test-results.txt` の L2 の行、出力と差分の画像 |
| 2. 輪郭の外側 1 画素が指定色 | 上の実行で、選んだ物のマスクから求めた輪郭の外側 1 画素の位置が、`EditorOverlayColors` の指定色であることを画素で調べる | 同上 |
| 3. Stats の値の取得 | 統合テスト（L2-i）で Runtime.exe を起動し、Display Stats（FR-DBG-02）のパネルの値を `DebugSubscribe` と `DebugValues` で取り、FPS、CPU / GPU 時間が 0 より大きい有限の値になる。GPU を使って起動する（D-TST-10） | `Build/test-log.txt` の xUnit の結果 |
| （規約）Debug Layer のエラーと警告が 0 | 上の実行で数える（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、ランタイム画像の Scene View 表示（FR-SV-01）、編集結果とランタイム応答のやり取り（FR-EDT-03。`SetSelection`）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）
- 受け入れ条件 3 は、Rendering Debugger の登録の仕組み（FR-DBG-01）と Display Stats（FR-DBG-02）を使う（どちらも表で前にある。決めたことの「並びの問題」）

この要件の受け入れ条件は、上の前の要件だけで確かめ終える（D-PH-14）。表で後ろの要件は、この要件の上に足すだけで、この要件の前提ではない: Gizmos メニューの表示切替（FR-SV-06）がグリッドとアイコンの切り替えを、クリック選択（ID バッファ）（FR-SV-04）がアイコンをクリックで選ぶ部分を、Local Volume のギズモ（FR-SV-07）が `--editor-overlay` の画像テストを足す（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2 の前後の関係）。この要件の画像テストは、グリッドとアイコンを常に描いた状態（切り替えは FR-SV-06 で足す）で撮る。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 選択アウトラインの色: sRGB (255, 102, 0)、不透明（Unity の Scene View の選択のオレンジに近い色。D-EDT-18）。テーマとは別にランタイム側の定数として持つ。
2. アイコンの画像: エディタと同じアイコンセット（Material Symbols。Q-EDT-10）からテクスチャを作り、画面上で一定の大きさで描く。作り方、置き場所、形式、台帳は、下の「決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）」の 1。
3. グリッド: Unity と同じく、y = 0 の XZ 平面に 1 m 間隔で描き、遠くで薄くする。
4. 統合テストで Stats の値を取る方法: Display Stats（FR-DBG-02）のパネルの値（`DebugSubscribe` と `DebugValues`）を使い、新しいメッセージを作らない。
5. ヘッドレスでエディタ用の表示を描く指定（`--editor-overlay`）は、この要件で作る（[FR-SV-07](FR-SV-07.md) の決めたこと 3。FR-SV-02 が先にある）。
- 並びの問題（D-PH-16）: Rendering Debugger の登録の仕組み（FR-DBG-01）と Display Stats（FR-DBG-02）を、ランタイム画像の Scene View 表示（FR-SV-01）の前に移したので、Stats の値はそのまま Display Stats のパネルから取れる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

1. アイコンのテクスチャの作り方: 画像のファイルは作らず、エディタのツールバーと同じフォント `Editor/Editor/Fonts/MaterialSymbolsOutlined.ttf`（FR-EDT-05 で同梱）を、Runtime.exe が実行時に ImGui のフォントの atlas に読み込んで、そのテクスチャで描く（ImGui の字の描き方のまま）。字形は Light が lightbulb（U+E0F0）、Camera が videocam（U+E04B）、Volume が tune（U+E429）、大きさは画面上で 20 画素。フォントはビルドで Runtime.exe の出力の `Fonts/` に写し、リポジトリには 1 つだけ置く。台帳（`Assets/LICENSES.json`）は、FR-EDT-05 で載せた `Editor/Editor/Fonts/` の項目のままで、足すものは無い。フォントが無いときは警告を書き、小さな四角を描く。impl/03 の実装（コミット 3a1619c）に合わせた。新しく作るものがいちばん少ない。
