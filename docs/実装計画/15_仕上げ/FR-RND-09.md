# FR-RND-09 任意の高品質影・拡散項

| 項目 | 内容 |
|---|---|
| まとまり | [15 仕上げ](../15_仕上げ.md) |
| 仕様書 | [任意/描画](../../仕様書/任意/描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[任意/描画](../../仕様書/任意/描画.md) §2、§3.1）、D-RND-03、D-RND-05、D-RND-11、Q-RND-04、U-09、D-ENG-52、D-ENG-60、D-ENG-62、D-VOL-10、D-CNV-06、D-TST-11、D-TST-12、[coding-style](../../rules/coding-style.md) から作った。任意で、完成の定義に入らない（U-09）。必須の要件のあとに、ほかの要件と同じ流れで作る（D-PH-22）。影は「影（CSM・シャドウアトラス）」（FR-RND-04）の `ShadowSettings`、`Shadows.hlsli`（`SampleCascadedShadow`、`Pcf5x5`）、BRDF は「Deferred 描画の骨格」（FR-RND-01）の `Brdf.hlsli`（`DiffuseLambert`）、Volume のオーバーライドは「GTAO と SSR」（FR-RND-07）の `ScreenSpaceAmbientOcclusion` と同じ置き方、Render Pipeline Asset は「Render Pipeline Asset の Inspector」（FR-INS-09）の `RenderPipelineAssetDesc` に合わせた。テストの画像は、07 で決めた形（1 画像 1 シーン、マニフェストの `scene` と `args`）で描く。

### 受け入れ条件（仕様書のまま）

共通: 既定のまま、必須の画像テストがすべて通る（golden を変えない）。**PCSS:** (a) 入の画像が golden と画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）の範囲内、(b) 地面に立てた柱の影で、根元から遠い位置の半影の幅が、近い位置より広い（画素を数える）。**Contact Shadows:** (a) 入の画像が golden と画像テストの行の範囲内、(b) 接地部のマスクの中の平均輝度が切より下がり、マスクの外は切と画像テストの行の範囲内。**Burley 拡散:** (a) 入の画像が golden と画像テストの行の範囲内、(b) シェーダの関数を compute で標本点ごとに評価し、CPU で計算した Burley 2012 の式と 1e-4 以内

要件: 任意項目: PCSS、Contact Shadows、Burley 拡散。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/RenderPipelineAssetDesc.h`、`RenderPipelineAssetLoader.cpp`（足す） | `DirectionalShadowFilter`（`Pcf5x5 = 0`、`Pcss = 1`）、`DiffuseModel`（`Lambert = 0`、`Burley = 1`） | `.renderpipeline` の `directionalShadowFilter` と `diffuseModel`（整数。D-ENG-61 (1)、D-ENG-62 (1)）。無いときは 0（既定。D-RND-11） |
| RenderPipeline | `RenderPipeline/Shadows/ShadowSettings.h`（足す） | `directional_filter`、`pcss_angular_diameter_degrees`、`pcss_blocker_samples`、`pcss_filter_samples` | PCSS の値は決めたこと 3 の暫定値。`RenderPipelineAsset::GetShadowSettings()` が Asset の欄を写す |
| RenderPipeline | `RenderPipeline/RenderPipelineAsset.h/.cpp`（足す） | `GetDiffuseModel()` | Deferred Lighting と Transparent のシェーダの変種を選ぶ |
| シェーダ | `Runtime/Shaders/Shadows.hlsli`（FR-RND-04 で作ったもの。足す） | `PcssBlockerSearch()`、`PcssPenumbraWidth()`、`SampleCascadedShadowPcss()` | Directional だけ。遮蔽物の探索（ポアソン円盤の標本）、半影の幅の見積もり（`(受け手の深度 − 遮蔽物の平均深度) × tan(角直径)` をテクセルに直す）、幅に合わせた可変の大きさのフィルタ。PCF 5×5 のときは今のまま。Point / Spot は PCF 5×5 のまま（D-RND-11 は Directional の影のフィルタ） |
| シェーダ | `Runtime/Shaders/Brdf.hlsli`（FR-RND-01 で作ったもの。足す） | `DiffuseBurley(NdotV, NdotL, LdotH, perceptualRoughness)` | Burley 2012 の拡散。`DIFFUSE_MODEL_BURLEY` の定義で `DiffuseLambert` と入れ替える（シェーダの変種。決めたこと 5） |
| RenderPipeline | `RenderPipeline/ScreenSpace/ContactShadows.h/.cpp` | `SDEngine::RenderPipeline::ContactShadows` | オーバーライド（`VolumeComponent` の派生。自己登録のマクロで、カテゴリは Lighting。D-VOL-10）。項目は Enabled（`enable`。既定 false）、強さ（`opacity`。0〜1、既定 1）、辿る長さ（`length`。0〜1 m、既定 0.15）。名前と既定は HDRP の Contact Shadows に合わせ、出典の URL を付ける（D-CNV-06。決めたこと 4）。`IsActive()` は `enable` が true で `opacity` が 0 より大きいとき |
| RenderPipeline | `RenderPipeline/ScreenSpace/ContactShadowsPass.h/.cpp` | `AddContactShadowsPass` | 深度バッファの上を、Directional の光の向きへ `length` だけ、固定の 16 歩（暫定。決めたこと 4）で辿り、当たれば影にする画面空間の接触影（`R8_UNORM` のマスク）。`IsActive()` が false ならパスを足さない（無効な効果のパス省略 FR-VOL-04 の形） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | Contact Shadows のマスクを、Directional の影の係数に掛ける（`min(影, 1 − opacity × (1 − マスク))`）。パスが無いときは 1 のテクスチャを渡す |
| シェーダ | `Runtime/Shaders/ScreenSpace/ContactShadows.hlsl` | `CSMain` | 置き場所は D-ENG-52 |
| シェーダ（テスト用） | `Runtime/Shaders/Lighting/BurleyDiffuseReadback.hlsl` | `CSMain` | 与えた標本点の並び（NdotV、NdotL、LdotH、perceptualRoughness）で `DiffuseBurley` を評価し、バッファに書く（FR-RND-05 の `*Readback.hlsl` と同じ置き方） |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`（デモ v1 FR-DEMO-01 で作ったもの。足す）、`main.cpp` | — | `--render-pipeline-asset <パス>`（使う Render Pipeline Asset を指定する。無いときは今のとおり `Assets/` の中から選ぶ）を足す。名前は作るときに [40_検証](../../仕様書/品質/40_検証.md) の起動の引数の注に足す（決めたこと 6） |
| テストデータ | `Tests/Data/RenderPipeline/Pcss.renderpipeline`、`Burley.renderpipeline`（と `.meta`） | — | 既定の Asset から、`directionalShadowFilter: 1`、`diffuseModel: 1` だけを変えたもの |
| テストシーン | `Tests/Scenes/test_pcss.scene`、`test_contact_shadows.scene`、`test_burley.scene` | — | 決めたこと 7 の配置 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/BurleyDiffuseTests.cpp`、`Tests/Runtime.Tests/Common/BurleyReference.h/.cpp` | — | Burley (b)。GPU の評価と CPU の Burley 2012 の式を標本点ごとに比べる（doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/PcssPenumbraTests.cpp` | — | PCSS (b)。`test_pcss` を描いて読み戻し、半影の画素を数える（GPU のテスト） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ContactShadowsMaskTests.cpp` | — | Contact Shadows (b)。`test_contact_shadows` を入と切で描き、接地部のマスクの中と外を比べる（GPU のテスト） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/HighQualityShadowDefaultsTests.cpp` | — | 既定値（PCF 5×5、Lambert、Contact Shadows 切）と、Asset の読み書きの往復（CPU） |
| テスト | `Tests/Images/manifest.json`（足す） | — | `test_pcss`（`args`: `--render-pipeline-asset Tests/Data/RenderPipeline/Pcss.renderpipeline`）、`test_contact_shadows`、`test_burley`（`args`: `--render-pipeline-asset Tests/Data/RenderPipeline/Burley.renderpipeline`） |

### 手順

1. Asset の 2 つの欄、`ShadowSettings` の PCSS の値、`ContactShadows` のオーバーライドを作る。テストを先に書く（下の 1）。
2. `DiffuseBurley` と `BurleyDiffuseReadback.hlsl`、`BurleyReference` を作る。テストを先に書く（下の 2）。
3. PCSS を `Shadows.hlsli` に足し、`test_pcss.scene`、`Pcss.renderpipeline`、`--render-pipeline-asset` を作る。`PcssPenumbraTests` を通し、候補を作る。
4. `ContactShadowsPass` と `ContactShadows.hlsl` を作り、Deferred Lighting に掛ける。`test_contact_shadows.scene` を作り、`ContactShadowsMaskTests` を通し、候補を作る。
5. `test_burley.scene` と `Burley.renderpipeline` で候補を作る。
6. 既定のまま、06〜14 の画像テストが元の候補（承認後は golden）のまま通ることを確かめる（共通の条件。D-TST-12 の (1)）。合否は、平均絶対誤差と最大誤差を `Tests/tolerances.json` の許容値と比べて自動で決める（D-TST-27）。`Tools/Test-Images.ps1` で回し、承認済みの画像の FAIL だけを止める（D-PH-69）。新しい候補は golden を作るときなので、利用者が承認する。進める役は、まとまりのマージ後に未承認の候補を一覧にして利用者に渡し、承認を待たずに次へ進む（D-TST-26）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/HighQualityShadowDefaultsTests.cpp
TEST_CASE("high quality shadow and diffuse options default to off")
{
    const SDEngine::Asset::RenderPipelineAssetDesc desc = SDEngine::Asset::LoadRenderPipelineAsset(Tests::kDefaultPipelineYaml).value();
    CHECK(desc.directional_shadow_filter == SDEngine::Asset::DirectionalShadowFilter::Pcf5x5);
    CHECK(desc.diffuse_model == SDEngine::Asset::DiffuseModel::Lambert);
    const SDEngine::RenderPipeline::ContactShadows contact_shadows;
    CHECK_FALSE(contact_shadows.enable.value);
    CHECK_FALSE(contact_shadows.IsActive());
}

TEST_CASE("pcss and burley survive a save and load round trip")
{
    // directional_shadow_filter = Pcss、diffuse_model = Burley の desc を YAML に書いて読み戻し、
    // 値が同じで、YAML に directionalShadowFilter: 1 と diffuseModel: 1 があることを確かめる
}

// Tests/Runtime.Tests/RenderPipeline/BurleyDiffuseTests.cpp
TEST_CASE("Burley diffuse evaluated on the GPU matches the Burley 2012 formula within 1e-4")
{
    // NdotV、NdotL、LdotH を 0.05〜1 で 8 段、perceptualRoughness を 0〜1 で 5 段の格子（2560 点）を
    // BurleyDiffuseReadback.hlsl で評価して読み戻し、Tests::BurleyDiffuseReference と点ごとの差が 1e-4 以内であることを確かめる
    // 参照: fd90 = 0.5 + 2 LdotH² r、f = (1 + (fd90 − 1)(1 − NdotL)^5)(1 + (fd90 − 1)(1 − NdotV)^5) / π（Burley 2012 §5.3）
}

// Tests/Runtime.Tests/RenderPipeline/PcssPenumbraTests.cpp
TEST_CASE("PCSS penumbra is wider far from the pillar base than near it")
{
    // test_pcss を Pcss.renderpipeline で描いて出力を読み戻す。柱の根元から 0.5 m と 4 m の位置で、
    // 影の縁を横切る行の画素の輝度を取り、影の中と日向の輝度の 10%〜90% にある画素を半影として数える。
    // 遠い位置の数 > 近い位置の数を確かめ、2 つの数を MESSAGE で記録する
}

// Tests/Runtime.Tests/RenderPipeline/ContactShadowsMaskTests.cpp
TEST_CASE("contact shadows darken only the contact mask")
{
    // test_contact_shadows を Contact Shadows 入と切で描いて読み戻す。マスクは、深度から復元した床（y = 0）の画素のうち、
    // 箱の底面の縁から 0.1 m 以内のもの。マスクの中の平均輝度が 入 < 切、マスクの外の差が画像テストの行の範囲内
    // （tolerances.json の行を読む）であることを確かめる
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 共通：既定の画像 | 3 つとも既定のまま、06〜14 の画像テストを元の候補（承認後は golden）で全件回す | `Build/test-results.txt` |
| PCSS (a) 入の画像 | マニフェストの `test_pcss`（`--render-pipeline-asset Pcss`）を候補と比べる（≤ 1/255、≤ 8/255） | `Build/test-results.txt` の L2 の行 |
| PCSS (b) 半影の幅 | `PcssPenumbraTests`（GPU のテスト） | doctest の結果と、記録した 2 つの数 |
| Contact Shadows (a) 入の画像 | マニフェストの `test_contact_shadows`（シーンの Global Volume で入）を候補と比べる | `Build/test-results.txt` の L2 の行 |
| Contact Shadows (b) 接地部とその外 | `ContactShadowsMaskTests`（GPU のテスト） | doctest の結果 |
| Burley 拡散 (a) 入の画像 | マニフェストの `test_burley`（`--render-pipeline-asset Burley`）を候補と比べる | `Build/test-results.txt` の L2 の行 |
| Burley 拡散 (b) 式の精度 | `BurleyDiffuseTests`（GPU のテスト。1e-4） | doctest の結果 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- 影（CSM・シャドウアトラス）（FR-RND-04）、Deferred 描画の骨格（FR-RND-01）
- Render Pipeline Asset の Inspector（FR-INS-09）、無効な効果のパス省略（FR-VOL-04）、GTAO と SSR（FR-RND-07。オーバーライドとパスの置き方）
- 完成の定義の必須の要件がすべて終わっていること（任意/描画 §1、§3.5）

### 実装で確かめること

- PCSS の角直径（0.53°）で `test_pcss` の半影が画素で数えられる幅になるか。狭すぎるときは柱を高くする（シーンを変える。値は変えない）。
- Contact Shadows の 16 歩で、`length` 0.15 m のときに縞が出ないか（出るときは歩ごとのジッタを足す。歩数は変えない）。
- Render Pipeline Asset の Inspector（S-10）に 2 つの欄をどの見出しの下に出すか（Shadows と Lighting。25_Inspector の S-10 に足すときは仕様書を先に直す）。

### 決めたこと（2026-11-22）

1. PCSS、Contact Shadows、Burley 拡散の 3 つとも作り、個別に切り替えられるようにする（D-PH-22、D-RND-11）。
2. PCSS と Burley は Render Pipeline Asset で選ぶ。Directional の影のフィルタの既定は PCF 5×5、拡散の式の既定は Lambert。Contact Shadows は Volume のオーバーライド（Enabled、強さ、辿る長さ）に置き、既定は切（D-RND-11）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: PCSS の値は暫定で、太陽の角直径 0.53°、遮蔽物の探索 16 標本、フィルタ 32 標本にし、`ShadowSettings` に置く（Render Pipeline Asset の欄にはしない）。測った半影の幅と GPU 時間を記録し、最後の人の確認で決める。理由: 値を 1 か所にまとめ、欄が要るときは `ShadowSettings` を Asset から写すだけで済む。
4. 自己解決（D-PH-31）: Contact Shadows の項目の名前と既定は HDRP の Contact Shadows に合わせ（`enable` 既定 false、`opacity` 既定 1、`length` 既定 0.15 m）、辿る歩数は固定の 16（暫定。`ContactShadowsPass` の定数）にする。対象は Directional だけ。理由: Unity のシーンの値を写しやすく、歩数や対象のライトを欄にするときもオーバーライドに 1 つ足すだけで済む。
5. 自己解決（D-PH-31）: Burley は、`Brdf.hlsli` の関数を足し、Deferred Lighting と Transparent のシェーダをコンパイルの定義（`DIFFUSE_MODEL_BURLEY`）で切り替える変種にする（実行時の分岐にしない）。`perceptualRoughness` は Lit と同じ `1 − smoothness`。理由: 既定の Lambert の変種が今と同じコードになり golden が変わらず、式を足すときも定義を 1 つ足すだけで済む。
6. 自己解決（D-PH-31）: PCSS と Burley の画像は、テスト用の Render Pipeline Asset を起動の引数 `--render-pipeline-asset <パス>` で指定して描く（マニフェストの `args`）。理由: Asset の欄はシーンに書けないので、シーンを増やさずに 1 つの引数で選べ、ほかの Asset の欄の画像テストにも使える。
7. 自己解決（D-PH-31）: テストシーンは 3 つ作る。`test_pcss` は平面に高さ 3 m の柱を 1 本立て、Directional を斜め 45° から当て、カメラは真上から影の全長を入れる。`test_contact_shadows` は平面に箱を 3 つ置き、カメラを低く斜めにして接地部を入れ、Global Volume で Contact Shadows を入にする。`test_burley` は Smoothness 0、0.5、1 の白い球を 3 つ並べ、Directional 1 灯で縁が見えるカメラにする。作るときに 40_検証 §3.8 のシーンの表に足す（FR-TST-04 の手順）。理由: 受け入れ条件の (b) が読み戻しで数えやすい配置で、1 画像 1 シーンの形のまま足せる。
