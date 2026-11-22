# FR-RND-04 影（CSM・シャドウアトラス）

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-RND-05（CSM 4 分割、テクセルスナップ、PCF 5×5、Point / Spot のシャドウアトラス）、Q-TOON-04（トゥーンは影を受ける）、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、D-TST-12、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: 影のテストシーン `test_shadows`（CSM 4 分割と、Point / Spot のシャドウアトラス）の画像テスト。`test_shadows` は、新しいテストシーンとして [40_検証.md](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/Light.h`（足す） | `SDEngine::Scene::Light` | Unity と同じく、Shadow Type（No Shadows / Soft Shadows）、Depth Bias、Normal Bias を足す。Inspector には型情報からの自動表示（FR-INS-03）で出る |
| RenderPipeline | `RenderPipeline/Shadows/CascadedShadowMap.h/.cpp` | `SDEngine::RenderPipeline::CascadedShadowSetup` | Directional の 4 分割の範囲と、分割ごとのライトの射影を求める。分割は対数と均等を半分ずつ混ぜる（λ = 0.5）。射影の原点をシャドウマップのテクセルの単位にスナップして、カメラが動いても影が揺れないようにする（D-RND-05） |
| RenderPipeline | `RenderPipeline/Shadows/ShadowAtlas.h/.cpp` | `SDEngine::RenderPipeline::ShadowAtlas` | Point / Spot の影を 4096 × 4096 の 1 枚のアトラスに割り当てる。Point は 6 面をアトラスに並べる。入りきらないときは、カメラに近いライトから残す |
| RenderPipeline | `RenderPipeline/Passes/ShadowMapPass.h/.cpp` | `SDEngine::RenderPipeline::ShadowMapPass` | パス 3。Shadow Type が Soft Shadows のライトだけ、CSM 配列とシャドウアトラスに深度を描く。ライトの Depth Bias と Normal Bias を掛ける |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | Shadows のスタブを、CSM とアトラスを PCF 5×5 で引く形に置き換える |
| RenderPipeline | `RenderPipeline/Shadows/ShadowSettings.h` | `SDEngine::RenderPipeline::ShadowSettings` | Max Distance（既定 150 m）、Cascade Count（既定 4）、Resolution（既定 2048）。S-10 の図の値を既定値にする。Render Pipeline Asset（FR-INS-09）ができたら、そこから値を受け取る。それまではこの構造体の既定値を使う |
| シェーダ | `Runtime/Shaders/ShadowCaster.hlsl` | `VSMain`、`PSMain` | 影の深度を描く。Normal Bias は頂点を法線方向にずらして掛ける |
| シェーダ | `Runtime/Shaders/Shadows.hlsli` | `SampleCascadedShadow`、`SampleAtlasShadow`、`Pcf5x5` | 影の参照。Deferred Lighting、Transparent、トゥーン（FR-TOON-03）が共有する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/CascadeSplitTests.cpp` | — | 分割の範囲（λ = 0.5）と、テクセルスナップ（カメラを 1 テクセル未満動かしても射影が変わらない）の CPU テスト |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ShadowAtlasTests.cpp` | — | アトラスの割り当て（Point の 6 面、入りきらないときにカメラに近い順に残す）の CPU テスト |
| テストシーン | `Tests/Scenes/test_shadows.scene` | — | 平面に柱と箱を並べ、奥まで続く列で 4 つの分割の境目が画面に入るようにする。Point と Spot を 1 つずつ置き、どちらも影を落とす。カメラと太陽の向きは固定 |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- PCSS と Contact Shadows は任意項目で、作らない（[任意/描画](../../仕様書/任意/描画.md)）。
- Light の Shadow Type、Depth Bias、Normal Bias は、仕様書（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の Light の項目）に無いので、仕様書を直してから作る。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| `test_shadows` の画像テスト | ヘッドレス実行（FR-TST-01）で描き、候補（`Tests/Images/test_shadows.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする（`--gpu-validation`） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）テクセルスナップ | CPU テストで、カメラを少しずつ動かしたときの分割ごとの射影の原点がテクセルの格子に乗ることを確かめる（L1） | `Build/test-results.txt` の該当行 |
| （補助）アトラスの割り当て | `ShadowAtlasTests.cpp`（L1） | `Build/test-results.txt` の該当行 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: Shadows のスタブを本物に替えるので、前のテストシーン（`test_furnace`、`test_clustered_lights` など）のライトは Shadow Type を No Shadows にして保存し、候補画像を変えない | `Build/test-results.txt` の L2 の行（前のシーンが候補のまま PASS） |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03。Point / Spot ライト）
- テストシーンの一覧（FR-TST-04）

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_shadows` は、平面に柱と箱を並べ、奥まで続く列で 4 つの分割の境目が画面に入るようにする。Point と Spot を 1 つずつ置き、どちらも影を落とす。カメラと太陽の向きは固定。
2. CSM の既定値は S-10 の図の値（Max Distance 150 m、Cascade Count 4、Resolution 2048）。分割は対数と均等を半分ずつ混ぜる（λ = 0.5）。
3. シャドウアトラスは 4096 × 4096 の 1 枚で、Point は 6 面をアトラスに並べる。入りきらないときは、カメラに近い順に残す。
4. ライトごとの影の有無は、Unity と同じく Light の Shadow Type（No Shadows / Soft Shadows）で持つ。仕様書を先に直す。
5. 深度バイアスは、Unity と同じく Light の Depth Bias と Normal Bias で持つ。仕様書を先に直す。
