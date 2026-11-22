# FR-GI-02 リファレンス・パストレーサ

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-GI-07、D-GI-11、D-TST-04、D-TST-05、D-TST-09、D-TST-11、D-EDT-16、D-ENG-52、U-03、[40_検証](../../仕様書/品質/40_検証.md) §3.4、§3.7、§3.8、規約から作った。SCGI の正解を作るため、SCGI より先に作る（D-GI-07）。

### 受け入れ条件（仕様書のまま）

1. Cornell Box と Sponza の 4096 spp の正解画像（間接拡散のみ。D-GI-07）を「候補」として保存する（承認は、すべて作り終えたあとにまとめて行う。U-03-4、D-PH-09）。
2. パストレーサ自身の正しさ: furnace（一様に光る閉じた球の内側に、アルベド 1 の物体を置く）で、無限バウンスで描いた放射輝度が、光源（球の内面）の輝度と ±2%（D-TST-04 のホワイトファーネスと同じ値）。
3. 無限に広い平面が一様な空から受ける放射照度は、暫定値（案）「式の値と ±1%」で進める。
4. 乱数の種を変えた 4096 spp の 2 枚の相対平均差は、暫定値（案）「≤ 1%」で進める。

(3)(4) は、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。4096 spp のノイズの大きさは測らないと分からない）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PathTracer.h/.cpp` | `SDEngine::RenderPipeline::PathTracer` | プログレッシブに蓄積するパストレーサ。モードは「全部」と「間接拡散のみ」。spp、乱数の種、最大バウンス（無限バウンスはロシアンルーレットで打ち切る）を持つ。カメラやシーンが変わったら蓄積をやり直す。光源は、シーンのライトに加え、大気散乱の空（FR-RND-05 の LUT か環境キューブ）と太陽の Directional Light を扱う（D-GI-11。デモ v2 の比較 FR-DEMO-02 のため） |
| RenderPipeline | `RenderPipeline/Passes/PathTracerPass.h/.cpp` | `SDEngine::RenderPipeline::PathTracerPass` | RenderGraph のパス（compute、`RayQuery`）。蓄積バッファ（float）に 1 フレーム分のサンプルを足す。パストレーサで描くときは、ライティングのパスの代わりに出力へ書く |
| シェーダ | `Runtime/Shaders/Raytracing/PathTracer.hlsl` | `CSMain` | 経路の追跡、BRDF のサンプリング（Lambert。D-RND-03）、光源（ライト、空、太陽）のサンプリング、乱数（置き場所は D-ENG-52） |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | — | 起動の引数 `--path-tracer <all または indirect-diffuse>`、`--spp <数>`、`--seed <数>` を足し（D-EDT-16）、ヘッドレス実行でパストレーサの画像を書き出す |
| Core | `Core/ImageCompare.h/.cpp`（FR-TST-01 で作ったもの。足す） | 相対平均差の関数 | 2 枚の float の画像の相対平均差（誤差）。FR-GI-04 と FR-DEMO-02 でも使う |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PathTracerTests.cpp` | — | 受け入れ条件 2〜4（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |
| 画像 | `test_cornell_box`、`test_sponza` の正解画像 | — | 4096 spp、間接拡散のみ。候補として `Tests/Images/` に保存し、`Tests/Images/manifest.json` に登録する（D-TST-09） |

- Sponza は `Tools/GetSponza.ps1` で `Tests/Data/Sponza/` に取る。無いときは理由を付けて SKIP にする（D-TST-09）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 正解画像を候補として保存 | `Runtime.exe --scene <test_cornell_box または test_sponza> --path-tracer indirect-diffuse --spp 4096 --seed <数>` で描き、候補として `manifest.json` に登録する（`approved` は false） | 画像と `manifest.json` の行 |
| 2. furnace ±2% | `PathTracerTests`: `test_furnace`（[40_検証](../../仕様書/品質/40_検証.md) §3.8。D-GI-11）を描き、放射輝度と光源の輝度の差を求める | doctest の結果（`Build/test-log.txt`） |
| 3. 一様な空の下の平面 ±1%（暫定） | 同じテストで、測る点の高さに比べて十分大きな平面の中央で放射照度を測り、式の値（一様な空の放射輝度 × π）と比べる。平面の大きさによる差を式で見積もり、測った値と一緒に記録する | doctest の結果と、記録した値 |
| 4. 種を変えた 2 枚の差 ≤ 1%（暫定） | 同じテストで、種を変えて 4096 spp を 2 回描き、相対平均差を記録する | 同上 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04。`test_cornell_box`、`test_sponza`、`test_furnace`）
- Deferred 描画の骨格（FR-RND-01。マテリアルの読み方を合わせる）
- 大気散乱の空と環境光（FR-RND-05。空と太陽を光源にする）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. パストレーサで描くときは、Runtime.exe に `--path-tracer <all または indirect-diffuse>`、`--spp <数>`、`--seed <数>` を足して起動する（D-EDT-16 で決定記録に入った）。
2. furnace のシーンは、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_furnace` を使う（D-GI-11 と同じ）。一様な環境は、無限に遠い光る球の内側と同じなので、条件の中身を満たす。
3. 「無限に広い平面」は、測る点の高さに比べて十分大きな平面の中央で測り、平面の大きさによる差を式で見積もって記録する。
