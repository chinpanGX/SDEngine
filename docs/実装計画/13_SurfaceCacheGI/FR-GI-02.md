# FR-GI-02 リファレンス・パストレーサ

| 項目 | 内容 |
|---|---|
| まとまり | [13 Surface Cache GI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-GI-07、D-TST-04、D-TST-05、U-03、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、規約から作った。SCGI の正解を作るため、SCGI より先に作る（D-GI-07）。

### 受け入れ条件（仕様書のまま）

1. Cornell Box と Sponza の 4096 spp の正解画像（間接拡散のみ。D-GI-07）を「候補」として保存する（承認は、すべて作り終えたあとにまとめて行う。U-03-4、D-PH-09）。
2. パストレーサ自身の正しさ: furnace（一様に光る閉じた球の内側に、アルベド 1 の物体を置く）で、無限バウンスで描いた放射輝度が、光源（球の内面）の輝度と ±2%（D-TST-04 のホワイトファーネスと同じ値）。
3. 無限に広い平面が一様な空から受ける放射照度は、暫定値（案）「式の値と ±1%」で進める。
4. 乱数の種を変えた 4096 spp の 2 枚の相対平均差は、暫定値（案）「≤ 1%」で進める。

(3)(4) は、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。4096 spp のノイズの大きさは測らないと分からない）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PathTracer.h/.cpp` | `SDEngine::RenderPipeline::PathTracer` | プログレッシブに蓄積するパストレーサ。モードは「全部」と「間接拡散のみ」。spp、乱数の種、最大バウンス（無限バウンスはロシアンルーレットで打ち切る）を持つ。カメラやシーンが変わったら蓄積をやり直す |
| RenderPipeline | `RenderPipeline/Passes/PathTracerPass.h/.cpp` | `SDEngine::RenderPipeline::PathTracerPass` | RenderGraph のパス（compute、`RayQuery`）。蓄積バッファ（float）に 1 フレーム分のサンプルを足す。パストレーサで描くときは、ライティングのパスの代わりに出力へ書く |
| シェーダ | `Raytracing/PathTracer.hlsl` | `CSMain` | 経路の追跡、BRDF のサンプリング（Lambert。D-RND-03）、光源のサンプリング、乱数 |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | ヘッドレス実行でパストレーサの画像を書き出す（「確認したいこと」の 1） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PathTracerTests.cpp` | — | 受け入れ条件 2〜4 |
| 画像 | `test_cornell_box`、`test_sponza` の正解画像 | — | 4096 spp、間接拡散のみ。候補として保存する（`Tests/Images/manifest.json`） |

- 相対平均差（誤差）の計算は、画像比較の CLI（FR-TST-01）に足すか、テストの共通の関数に置く。FR-GI-04 と FR-DEMO-02 でも使う。
- シェーダの置き場所は、FR-RHI-02 の「確認したいこと」の 3 に従う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 正解画像を候補として保存 | ヘッドレスで `test_cornell_box` と `test_sponza` を 4096 spp で描き、候補として `manifest.json` に登録する（`approved` は false） | 画像と `manifest.json` の行 |
| 2. furnace ±2% | `PathTracerTests`: furnace のシーン（「確認したいこと」の 2）を描き、放射輝度と光源の輝度の差を求める | doctest の結果（`Build/test-log.txt`） |
| 3. 一様な空の下の平面 ±1%（暫定） | 同じテストで、平面の放射照度を式の値（一様な空の放射輝度 × π）と比べ、値を記録する | doctest の結果と、記録した値 |
| 4. 種を変えた 2 枚の差 ≤ 1%（暫定） | 同じテストで、種を変えて 4096 spp を 2 回描き、相対平均差を記録する | 同上 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04。`test_cornell_box`、`test_sponza`、`test_furnace`）
- Deferred 描画の骨格（FR-RND-01。マテリアルの読み方を合わせる）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **パストレーサで描くときの起動のしかた。** ヘッドレス実行（FR-TST-01）の引数に、パストレーサのモードと spp と乱数の種が無い。（おすすめ: `Runtime.exe` に `--path-tracer <all または indirect-diffuse>`、`--spp <数>`、`--seed <数>` を足し、[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の行を先に書き換える）
2. **furnace のシーン。** [40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_furnace` は「白い球を一様な白い環境に置く」で、受け入れ条件 2 の「一様に光る閉じた球の内側に物体を置く」と形が違う。（おすすめ: `test_furnace` を使う。一様な環境は、無限に遠い光る球の内側と同じなので、条件の中身を満たす）
3. **「無限に広い平面」の作り方。** 三角形では無限にできない。（おすすめ: 測る点の高さに比べて十分大きな平面の中央で測り、平面の大きさによる差を式で見積もって記録する）
