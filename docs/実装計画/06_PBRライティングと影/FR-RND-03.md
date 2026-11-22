# FR-RND-03 クラスタードライトと透明パス

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBR ライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2）、D-RND-04（透明は Forward+、Premultiplied Alpha）、D-RND-05（クラスタードカリング 16×9×24）、D-CNV-04（光の単位）、[coding-style](../../rules/coding-style.md) から作った。着手するときに詳細に書き足す。

### 受け入れ条件（仕様書のまま）

確定: 1024 灯シーン `test_clustered_lights`（1024 灯、透明物を含む）の画像テスト。`test_clustered_lights` は、新しいテストシーンとして [40_検証.md](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ | ファイル | クラス・関数 | 役割 |
|---|---|---|---|
| Scene | `Scene/Components/Light.h`（足す） | `SDEngine::Scene::Light` | Point / Spot の項目（Range、Spot Angle、単位 lm / cd。D-CNV-04）を足す。コンポーネントとして足す（FR-ECS-07） |
| RenderPipeline | `RenderPipeline/PunctualLights.h/.cpp` | `SDEngine::RenderPipeline::PunctualLightBuffer` | ECS から取り出した Point / Spot ライトを GPU のバッファに詰める。毎フレームの確保をしない（D-ENG-37） |
| RenderPipeline | `RenderPipeline/Passes/ClusteredLightCullingPass.h/.cpp` | `SDEngine::RenderPipeline::ClusteredLightCullingPass` | パス 7。16×9×24 のクラスタごとのライトリストをコンピュートシェーダーで作る（D-RND-05） |
| RenderPipeline | `RenderPipeline/Passes/TransparentPass.h/.cpp` | `SDEngine::RenderPipeline::TransparentPass` | パス 13。透明物を Forward+（クラスタのライトリスト）、Premultiplied Alpha で Scene Color に描く（D-RND-04） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | PunctualLights のスタブを、クラスタのライトリストを読む形に置き換える |
| シェーダ | `ClusteredLightCulling.hlsl` | `CSMain` | クラスタの AABB とライトの範囲の交差でリストを作る |
| シェーダ | `ClusteredLighting.hlsli` | `AccumulatePunctualLights` | クラスタのライトリストを読んで Point / Spot を足す。Deferred Lighting と Transparent とトゥーン（FR-TOON-03）が共有する |
| シェーダ | `Transparent.hlsl` | `VSMain`、`PSMain` | 透明の Lit マテリアル |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ClusterGridTests.cpp` | — | クラスタの分割と、ライトの割り当ての CPU 参照の検査 |
| テストシーン | `test_clustered_lights` | — | 1024 灯と透明物（中身は確認したいこと 1） |

- シェーダのファイルの置き場所は、[FR-RHI-02](../01_画面クリアと三角形/FR-RHI-02.md) の確認したいこと 3 で決まる。
- `test_clustered_lights` を [40_検証](../../仕様書/品質/40_検証.md) のシーンの表に足すのは、テストシーンの一覧（FR-TST-04）の作業として行う（表には名前と目的がすでにある）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| `test_clustered_lights` の画像テスト | ヘッドレス実行（FR-TST-01）で描き、候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）クラスタの割り当て | CPU 参照で求めたクラスタごとのライトの集合と、GPU のリストを読み戻して比べる（L1） | `Build/test-results.txt` の該当行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、固定露出と暫定トーンマップ（FR-RND-02）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、基本コンポーネントの Inspector 表示（FR-INS-05。Light の項目）
- テストシーンの一覧（FR-TST-04）

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`test_clustered_lights` の中身**（仕様書が「作り始めるときに決める」とする）。おすすめ: 平面と箱を並べた単純な場に、固定のシードで位置と色を決めた Point / Spot を合わせて 1024 灯置き、Premultiplied Alpha の透明の板を数枚重ねる。カメラは固定。
2. **クラスタの奥行きの分け方。** 24 分割とだけ決まっている。おすすめ: 奥行きを対数で分ける（near と far はカメラの値）。
3. **1 クラスタあたりのライトの上限と、超えたときの扱い。** おすすめ: 上限を決めて超えた数を Rendering Debugger で数えられるようにし、超えたライトは捨てる（`test_clustered_lights` では超えない配置にする）。
4. **Point / Spot の減衰の式。** Range を持つことだけが分かっている。おすすめ: 逆 2 乗に Range で 0 へ落とす窓関数を掛ける（URP、HDRP と同じ考え方）。
5. **透明物の並べ方。** おすすめ: 物体の中心のカメラからの距離で、奥から手前へ並べる。
