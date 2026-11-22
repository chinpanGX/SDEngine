# FR-RND-04 影（CSM・シャドウアトラス）

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-RND-05（CSM 4 分割、テクセルスナップ、PCF 5×5、Point / Spot のシャドウアトラス）、Q-TOON-04（トゥーンは影を受ける）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: 影のテストシーン `test_shadows`（CSM 4 分割と、Point / Spot のシャドウアトラス）の画像テスト。`test_shadows` は、新しいテストシーンとして [40_検証.md](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Shadows/CascadedShadowMap.h/.cpp` | `SDEngine::RenderPipeline::CascadedShadowSetup` | Directional の 4 分割の範囲と、分割ごとのライトの射影を求める。射影の原点をシャドウマップのテクセルの単位にスナップして、カメラが動いても影が揺れないようにする（D-RND-05） |
| RenderPipeline | `RenderPipeline/Shadows/ShadowAtlas.h/.cpp` | `SDEngine::RenderPipeline::ShadowAtlas` | Point / Spot の影を 1 枚のアトラスに割り当てる |
| RenderPipeline | `RenderPipeline/Passes/ShadowMapPass.h/.cpp` | `SDEngine::RenderPipeline::ShadowMapPass` | パス 3。CSM 配列とシャドウアトラスに深度を描く |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | Shadows のスタブを、CSM とアトラスを PCF 5×5 で引く形に置き換える |
| RenderPipeline | `RenderPipeline/Shadows/ShadowSettings.h` | `SDEngine::RenderPipeline::ShadowSettings` | Max Distance、Cascade Count、Resolution。Render Pipeline Asset（FR-INS-09）ができたら、そこから値を受け取る。それまではこの構造体の既定値を使う |
| シェーダ | `ShadowCaster.hlsl` | `VSMain`、`PSMain` | 影の深度を描く |
| シェーダ | `Shadows.hlsli` | `SampleCascadedShadow`、`SampleAtlasShadow`、`Pcf5x5` | 影の参照。Deferred Lighting、Transparent、トゥーン（FR-TOON-03）が共有する |
| テスト | `Tests/Runtime.Tests/RenderPipeline/CascadeSplitTests.cpp` | — | 分割の範囲と、テクセルスナップ（カメラを 1 テクセル未満動かしても射影が変わらない）の CPU テスト |
| テストシーン | `test_shadows` | — | CSM 4 分割と、Point / Spot のシャドウアトラス（中身は確認したいこと 1） |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。
- PCSS と Contact Shadows は任意項目で、作らない（[任意/描画](../../仕様書/任意/描画.md)）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| `test_shadows` の画像テスト | ヘッドレス実行（FR-TST-01）で描き、候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）テクセルスナップ | CPU テストで、カメラを少しずつ動かしたときの分割ごとの射影の原点がテクセルの格子に乗ることを確かめる（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、クラスタードライトと透明パス（FR-RND-03。Point / Spot ライト）
- テストシーンの一覧（FR-TST-04）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`test_shadows` の中身**（仕様書が「作り始めるときに決める」とする）。おすすめ: 平面に柱と箱を並べ、奥まで続く列で 4 つの分割の境目が画面に入るようにする。Point と Spot を 1 つずつ置き、どちらも影を落とす。カメラと太陽の向きは固定。
2. **CSM の分割の割合、Max Distance、解像度の既定値。** S-10 の図の 150 m、4、2048 は「値は例」とされている。おすすめ: S-10 の値を既定値にし、分割は対数と均等を半分ずつ混ぜる（λ = 0.5）。
3. **シャドウアトラスの大きさと、Point の 6 面の置き方、影を落とすライトの数の上限。** おすすめ: アトラスは 4096 × 4096 を 1 枚にし、Point は 6 面をアトラスに並べる。上限を超えたら、カメラに近い順に残す。
4. **ライトごとに影を落とすかの設定。** Light の項目に影の有無が無い。おすすめ: Unity と同じく Light に Shadow Type（No Shadows / Soft Shadows）を持たせる（Inspector の項目が増えるので、仕様書を先に直す）。
5. **深度バイアスの決め方。** おすすめ: Unity と同じく、Light に Depth Bias と Normal Bias を持たせる。4 と合わせて決める。
