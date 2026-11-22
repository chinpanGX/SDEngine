# FR-RND-10 FXAA

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2）、D-PP-01、D-ENG-52、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) の Final pass の図、規約から作った。任意で、完成の定義に入らない。TAA（FR-RND-06）と Final pass（FR-PP-01）のあとに作る。

### 受け入れ条件（仕様書のまま）

カメラの設定で None / FXAA / TAA を切り替えられる。画像の条件は、作ると決めたときに決める。

要件: FXAA。ポストプロセスの Final pass の `(FXAA)`（D-PP-01）。カメラの設定で、アンチエイリアスを None / FXAA / TAA から選ぶ（URP と同じ）。TAA は必須（FR-RND-06）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | Camera のコンポーネント（変える） | `AntiAliasing`（`None` / `Fxaa` / `Taa`） | カメラのアンチエイリアスの欄。既定は `Taa`（決めたことの 1）。型情報に登録し、Inspector に出す（「基本コンポーネントの Inspector 表示」FR-INS-05） |
| RenderPipeline | `RenderPipeline/PostProcess/FinalPass.h/.cpp`（FR-PP-01 で作ったもの。変える） | — | `Fxaa` のとき、Film Grain と Dither のあと、出力エンコードの前に FXAA を掛ける（14_ポストプロセスの図の順） |
| RenderPipeline | TAA のパス（FR-RND-06 で作ったもの。変える） | — | `Taa` のときだけ TAA のパスとジッタを入れる。`None` と `Fxaa` では入れない |
| シェーダ | `Runtime/Shaders/PostProcess/Fxaa.hlsl` | — | FXAA（置き場所は D-ENG-52） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/AntiAliasingModeTests.cpp` | — | 3 つの設定で、RenderGraph に入るパス（TAA、FXAA）が期待どおりになる。既定が `Taa` であることも確かめる |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| None / FXAA / TAA を切り替えられる | `AntiAliasingModeTests`: 設定ごとに RenderGraph を組み、TAA と FXAA のパスの有無が期待どおり（None は両方なし、FXAA は FXAA だけ、TAA は TAA だけ） | doctest の結果（`Build/test-log.txt`） |
| 既定が TAA で、今の画像テストが変わらない | 既存の画像テスト（`RunTests.bat` の L2）がそのまま通る | `Build/test-results.txt` |
| 画像の条件 | 作ると決めたときに決めて、この表に書き足す | — |

### 先に要るもの

- TAA とジッタ（FR-RND-06）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。Final pass）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera の欄）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. アンチエイリアスの既定は TAA にして、今のシーンと画像テストの結果を変えない。

### 確認したいこと（利用者に聞く）

1. **作るかどうかと、画像の条件。** 必須がすべて終わった時点で利用者に聞く。（おすすめ: 作るなら、画像の条件は他のポストプロセスと同じ「画像テスト」の行（≤ 1/255、≤ 8/255）で候補と比べる案を出す）
