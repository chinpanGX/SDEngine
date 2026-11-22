# FR-SV-07 Local Volume のギズモ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05）、[13_Volume](../../仕様書/描画/13_Volume.md)、[12_描画](../../仕様書/描画/12_描画.md) のパス構成（D-RND-01 の 16「Editor Overlay」）、決定記録（D-EDT-22。「Gizmos が有効なら」は Gizmos メニューの Volume の項目、D-ENG-59。テストシーンのファイル）、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 画像テスト。

画像テストの許容値は D-TST-04（決定的なパス、同じマシンで 平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。golden の承認は最後の人の確認で行い（D-PH-09）、それまでは「候補との差」で判定する（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2）。

### 作るファイルとクラス（名前と役割だけ）

Gizmos が有効なら（Gizmos メニューの Volume の項目が有効なとき。FR-SV-06 で足した `ViewOptions` の値。既定は有効。D-EDT-22）全部の Local Volume を描き、選んだものを強調する。形状は実線、ブレンド距離の範囲は破線（S-05 の図）。Box の範囲は、各面を Blend Distance だけ外へ出した箱で近似する。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Runtime.exe | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | Volume のギズモの取り出し | Local の Volume の形状（Box / Sphere と大きさ。D-VOL-12）、ワールド行列、Blend Distance、選択の状態を `RenderScene` に足す（RenderPipeline は Scene を参照しない） |
| RenderPipeline | `EditorOverlay/VolumeGizmoRenderer.h/.cpp` | `VolumeGizmoRenderer` | Editor Overlay のパス（D-RND-01 の 16）で、形状を実線、ブレンド距離の範囲を破線で描く。エディタ用の表示を描くときで、`ViewOptions` の Volume の項目が有効なときだけ描く（D-EDT-22）。色は FR-SV-02 の `EditorOverlayColors` の定数から読む（値は決めたこと 4）。毎フレームのヒープ確保をしない（NFR-11） |
| テストシーン | `Tests/Scenes/test_volume_gizmo.scene`（D-TST-09） | — | Box と Sphere の Local Volume を 1 つずつ（片方を選択）、カメラ固定 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行と画像比較 CLI（FR-TST-01）に、ビューポート内オーバーレイ表示（FR-SV-02）で足したエディタ用の表示を描く引数（`--editor-overlay`）を付けて描き、候補の画像と D-TST-04 の許容値で比べる（`--compare`）。新しい候補は `Tests/Images/`（D-TST-09）に保存して、最後の人の確認に回す | `Build/test-results.txt` の L2 の行、出力画像と差分の画像 |
| （規約）Debug Layer のエラーと警告が 0 | 上の実行で数える（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01。`Volume` のコンポーネントと形状）、ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- ランタイム画像の Scene View 表示（FR-SV-01）、ビューポート内オーバーレイ表示（FR-SV-02。`--editor-overlay`）、移動・回転・拡大ギズモ（FR-SV-05）、Gizmos メニューの表示切替（FR-SV-06）
- Render Graph のパス登録（FR-RG-01）、ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. データの集め方と描き方: 描画データの取り出し（FR-ECS-04）がこの前にあるので、`RenderExtractSystem` で線の入力を `RenderScene` に集め、Editor Overlay のパス（D-RND-01 の 16）で描く。
2. 表示の条件と形: Unity と同じく、Gizmos が有効なら（Gizmos メニューの Volume の項目が有効なとき。D-EDT-22）全部の Local Volume を描き、選んだものを強調する。形状は実線、ブレンド距離の範囲は破線。Box の範囲は各面を Blend Distance だけ外へ出した箱で近似する。
3. ヘッドレスでの描き方: ヘッドレス実行と画像比較 CLI（FR-TST-01）に、エディタ用の表示を描く指定（`--editor-overlay`）を足す。FR-SV-02 の画像テストも同じ指定を使う（先にある FR-SV-02 で作る）。
4. ギズモの色（D-EDT-18）: sRGB (51, 204, 26)（Unity の Volume のギズモの既定色 (0.2, 0.8, 0.1) と同じ）。選んでいないものは、形状の実線の不透明度 0.5、ブレンド距離の範囲の破線 0.25。選んだものは、実線 1.0、破線 0.5 にし、形状の面を同じ色の不透明度 0.1 で塗る。
