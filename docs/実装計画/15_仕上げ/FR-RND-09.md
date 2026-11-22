# FR-RND-09 任意の高品質影・拡散項

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2、§3.1）、D-RND-03、D-RND-05、Q-RND-04、U-09、D-ENG-52 から作った。任意で、完成の定義に入らない（U-09）。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。

### 受け入れ条件（仕様書のまま）

共通: 既定のまま、必須の画像テストがすべて通る（golden を変えない）。**PCSS:** (a) 入の画像が golden と画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）の範囲内、(b) 地面に立てた柱の影で、根元から遠い位置の半影の幅が、近い位置より広い（画素を数える）。**Contact Shadows:** (a) 入の画像が golden と画像テストの行の範囲内、(b) 接地部のマスクの中の平均輝度が切より下がり、マスクの外は切と画像テストの行の範囲内。**Burley 拡散:** (a) 入の画像が golden と画像テストの行の範囲内、(b) シェーダの関数を compute で標本点ごとに評価し、CPU で計算した Burley 2012 の式と 1e-4 以内

要件: 任意項目: PCSS、Contact Shadows、Burley 拡散。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| シェーダ | 影のフィルタ（「影（CSM・シャドウアトラス）」FR-RND-04 で作ったもの。`Runtime/Shaders/` の下。変える） | PCSS のフィルタ | Directional の PCF 5×5（D-RND-05）の代わりに選べる PCSS。遮蔽物の探索、半影の幅の見積もり、可変の大きさのフィルタ |
| RenderPipeline | `RenderPipeline/Passes/ContactShadowsPass.h/.cpp` | `SDEngine::RenderPipeline::ContactShadowsPass` | 深度バッファの上を光の向きへ短く辿る、画面空間の接触影。Deferred Lighting の影に掛ける |
| シェーダ | BRDF の共通ヘッダ（「Deferred 描画の骨格」FR-RND-01 で作ったもの。`Runtime/Shaders/` の下。変える） | Burley の拡散項 | Lambert（D-RND-03）の代わりに選べる Burley 拡散 |
| Render Pipeline Asset | Directional の影のフィルタ、拡散の式 | — | PCF 5×5 / PCSS、Lambert / Burley を選ぶ。既定は PCF 5×5 と Lambert |
| Volume | Contact Shadows オーバーライド | — | Enabled、強さ、辿る長さを設定する。既定は切 |
| テスト | 必須の画像テストと各機能の画像テスト | — | 既定と各機能の入の golden、柱の半影幅、接地部のマスク内外を検証する |
| テスト | Burley 拡散の compute テスト | — | 標本点ごとに CPU の Burley 2012 の式と照合する |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 共通：既定の画像 | 3 つとも既定のまま、必須の画像テストを元の golden で全件実行する | `Build/test-log.txt` |
| PCSS (a) 入の画像 | PCSS を選び、golden との平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 を確かめる | `Build/test-log.txt` |
| PCSS (b) 半影の幅 | 地面に立てた柱の影で半影の画素を数え、根元から遠い位置の幅が近い位置より広いことを確かめる | `Build/test-log.txt` |
| Contact Shadows (a) 入の画像 | Volume で有効にし、golden との平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 を確かめる | `Build/test-log.txt` |
| Contact Shadows (b) 接地部とその外 | 入と切の画像を比べる。接地部のマスク内では入の平均輝度が低いこと、マスク外では平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 を確かめる | `Build/test-log.txt` |
| Burley 拡散 (a) 入の画像 | Burley を選び、golden との平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 を確かめる | `Build/test-log.txt` |
| Burley 拡散 (b) 式の精度 | 標本点ごとに compute の評価値と CPU の Burley 2012 の式の差が 1e-4 以内であることを確かめる | `Build/test-log.txt` |

### 先に要るもの

- 影（CSM・シャドウアトラス）（FR-RND-04）、Deferred 描画の骨格（FR-RND-01）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1、§3.5）

### 決めたこと（2026-11-22）

1. PCSS、Contact Shadows、Burley 拡散の 3 つとも作り、個別に切り替えられるようにする（D-PH-22、D-RND-11）。
2. PCSS と Burley は Render Pipeline Asset で選ぶ。Directional の影のフィルタの既定は PCF 5×5、拡散の式の既定は Lambert。Contact Shadows は Volume のオーバーライド（Enabled、強さ、辿る長さ）に置き、既定は切（D-RND-11）。
