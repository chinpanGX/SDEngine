# FR-SV-07 Local Volume のギズモ

| 項目 | 内容 |
|---|---|
| まとまり | [04 Volume のコアと Inspector](../04_VolumeのコアとInspector.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05）、[13_Volume](../../仕様書/描画/13_Volume.md)、[12_描画](../../仕様書/描画/12_描画.md) のパス構成（D-RND-01 の 16「Editor Overlay」）、決定記録、規約から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

1. 画像テスト。

画像テストの許容値は D-TST-04（決定的なパス、同じマシンで 平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）。golden の承認は最後の人の確認で行い（D-PH-09）、それまでは「候補との差」で判定する（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2）。

### 作るファイルとクラス（名前と役割だけ）

描き方が決まるまでは案（確認したいこと 1）。

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Runtime.exe | `Runtime/Runtime/EditorView/VolumeGizmoCollector.h/.cpp` | `VolumeGizmoCollector` | ECS から Local の Volume の形状（Box / Sphere）、ワールド行列、Blend Distance を集め、Scene に依存しない線の入力にする（RenderPipeline は Scene を参照しない） |
| RenderPipeline | `EditorOverlay/VolumeGizmoRenderer.h/.cpp` | `VolumeGizmoRenderer` | Editor Overlay のパス（D-RND-01 の 16）で、形状とブレンド距離の範囲を線で描く。エディタで表示しているときだけ描く。毎フレームのヒープ確保をしない（NFR-11） |
| テストシーン | `test_volume_blend`（D-TST-05）か、ギズモ用のシーン | — | Box と Sphere の Local Volume を 1 つずつ、カメラ固定 |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行と画像比較 CLI（FR-TST-01）でギズモ込みの 1 枚を描き、候補の画像と D-TST-04 の許容値で比べる。新しい候補は保存して、最後の人の確認に回す | `Build/test-results.txt` の L2 の行、出力画像と差分の画像 |
| （規約）Debug Layer のエラーと警告が 0 | 上の実行で数える（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01。`Volume` のコンポーネントと形状）
- ランタイム画像の Scene View 表示（FR-SV-01）、移動・回転・拡大ギズモ（FR-SV-05。ビューポート内の描画の土台）、Gizmos メニューの表示切替（FR-SV-06）
- Render Graph のパス登録（FR-RG-01）、ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 確認したいこと（決まるまで作業の計画に書かない）

1. 描き方とデータの集め方。ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）は次のまとまりで、RenderGraph のパスは ECS を直接見ない。おすすめ: Runtime.exe が ECS から線の入力を集め、Editor Overlay のパス（D-RND-01 の 16）で描く。FR-ECS-04 で、集める処理を描画データの取り出しにまとめる。
2. 表示の条件、色、ブレンド距離の形。おすすめ: Unity と同じく、Gizmos が有効なら全部の Local Volume を描き、選んだものを強調する。形状は実線、ブレンド距離の範囲は破線（S-05 の図）で、Box の範囲は各面を Blend Distance だけ外へ出した箱で近似する。色は利用者が決める。
3. ヘッドレスでギズモを描く方法（Editor Overlay は「エディタで表示しているときだけ」）。おすすめ: ヘッドレス実行と画像比較 CLI（FR-TST-01）に、エディタ用の表示を描く指定を足す。ビューポート内オーバーレイ表示（FR-SV-02）の画像テストも同じ指定を使う。
