# FR-RND-10 FXAA

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2）、D-PP-01、D-ENG-52、[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) の Final pass の図、規約から作った。任意で、完成の定義に入らない。TAA（FR-RND-06）と Final pass（FR-PP-01）のあとに作る。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。

### 受け入れ条件（仕様書のまま）

(a) カメラの Anti-aliasing を None / FXAA / TAA で切り替えられる。インスペクタに 3 つの選択肢が出て、選んだ値がシーンの YAML に保存され、読み戻せる。(b) FXAA の画像が golden と画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）の範囲内。(c) 既定は TAA で、既存の画像テストの golden は変わらない

要件: FXAA。ポストプロセスの Final pass の `(FXAA)`（D-PP-01）。カメラの設定で、アンチエイリアスを None / FXAA / TAA から選ぶ（URP と同じ）。TAA は必須（FR-RND-06）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | Camera のコンポーネント（変える） | `AntiAliasing`（`None` / `Fxaa` / `Taa`） | カメラのアンチエイリアスの欄。既定は `Taa`（決めたことの 1）。型情報に登録し、Inspector に出す（「基本コンポーネントの Inspector 表示」FR-INS-05） |
| RenderPipeline | `RenderPipeline/PostProcess/FinalPass.h/.cpp`（FR-PP-01 で作ったもの。変える） | — | `Fxaa` のとき、Film Grain と Dither のあと、出力エンコードの前に FXAA を掛ける（14_ポストプロセスの図の順） |
| RenderPipeline | TAA のパス（FR-RND-06 で作ったもの。変える） | — | `Taa` のときだけ TAA のパスとジッタを入れる。`None` と `Fxaa` では入れない |
| シェーダ | `Runtime/Shaders/PostProcess/Fxaa.hlsl` | — | FXAA（置き場所は D-ENG-52） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/AntiAliasingModeTests.cpp` | — | 3 つの設定で、RenderGraph に入るパス（TAA、FXAA）が期待どおりになる。既定が `Taa` であることも確かめる |
| テスト | Inspector とシーン YAML のテスト | — | 3 つの選択肢と、それぞれの値の保存・読み戻しを確かめる |
| テスト | FXAA と既存の画像テスト | — | FXAA の golden 比較と、既定の TAA での既存の golden を検証する |

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (a) 選択・保存・読み戻し | Inspector に None / FXAA / TAA が出ることを確かめ、それぞれ選んでシーンを YAML に保存し、読み戻した値とモードに応じた描画パスを確認する | `Build/test-log.txt` |
| (b) FXAA の画像 | FXAA で描き、golden との平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255 を確かめる | `Build/test-log.txt` |
| (c) 既定の TAA | 既定値が TAA であることと、既存の画像テストが元の golden で通ることを確かめる | `Build/test-log.txt` |

### 先に要るもの

- TAA とジッタ（FR-RND-06）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。Final pass）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Camera の欄）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1）

### 決めたこと（2026-11-22）

1. アンチエイリアスの既定は TAA にして、今のシーンと画像テストの結果を変えない（D-PH-15）。
2. FXAA を作る（D-PH-22）。画像の条件は D-RND-11 に従う。
