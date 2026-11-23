# FR-RND-03 クラスタードライトと透明パス

| 項目 | 内容 |
|---|---|
| まとまり | [06 PBRライティングと影](../06_PBRライティングと影.md) |
| 仕様書 | [12_描画](../../仕様書/描画/12_描画.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[12_描画](../../仕様書/描画/12_描画.md) §2、§3.1 のパス表の 7 と 13）、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_clustered_lights`、[25_Inspector](../../仕様書/エディタ/25_Inspector.md) の S-03 の注（Light の Range、Spot Angle、Intensity の単位）、D-RND-04（透明は Forward+、Premultiplied Alpha）、D-RND-05（クラスタードカリング 16×9×24）、D-CNV-04（光の単位）、D-EDT-17 (6)（Intensity の単位の表）、置き場所（D-ENG-52、D-TST-09、D-ENG-59）、D-TST-11、[coding-style](../../rules/coding-style.md) から作った。Light のコンポーネントの名前は「基本コンポーネントの Inspector 表示」（FR-INS-05）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

確定: 1024 灯シーン `test_clustered_lights`（1024 灯、透明物を含む）の画像テスト。`test_clustered_lights` は、新しいテストシーンとして [40_検証.md](../../仕様書/品質/40_検証.md) のシーンの表に足す。中身は、この要件を作り始めるときに決める（Q-TST-03 と同じ扱い）

`test_clustered_lights` の中身は、40_検証 §3.8 の表にある（決めたこと 1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Light.h`（足す） | `SDEngine::Scene::Light` | FR-INS-05 で作った Light に、Point / Spot の項目（Range、Spot Angle、Inner Spot Angle。既定値は決めたこと 7）を足す。型情報の名前は Unity の Light のシリアライズ名から `m_` を除いたもの（D-ENG-61 (7)）。Type が Point / Spot のときだけ出す（`visibleIf`）。Intensity の単位の表（FR-INS-05 の `LightIntensityUnits`）は Point / Spot の単位（D-CNV-04。lm で持つ。決めたこと 6）を使う |
| RenderPipeline | `RenderPipeline/RenderScene.h`（足す） | `RenderLight` の範囲と角度 | `RenderExtractSystem`（FR-ECS-04）が Light から写す |
| RenderPipeline | `RenderPipeline/PunctualLights.h/.cpp` | `SDEngine::RenderPipeline::PunctualLightBuffer` | `RenderScene` の Point / Spot ライトを GPU の構造化バッファ（`PunctualLightGpu` の並び）に詰める。光の強さは物理単位から放射の値に変えて詰める（D-CNV-04）。バッファは最大数で起動時に作り、毎フレームは `UploadRingBuffer`（FR-RHI-03）で送る（毎フレームの確保をしない。D-ENG-37） |
| RenderPipeline | `RenderPipeline/ClusterGrid.h/.cpp` | `SDEngine::RenderPipeline::ClusterGrid`、`ComputeClusterIndex()`、`ComputeClusterBounds()` | 16×9×24 のクラスタ（D-RND-05）。奥行きは near と far（カメラの値）のあいだを対数で 24 に分ける。CPU と HLSL で同じ式。CPU の版はテストの参照に使う |
| RenderPipeline | `RenderPipeline/Passes/ClusteredLightCullingPass.h/.cpp` | `SDEngine::RenderPipeline::AddClusteredLightCullingPass()` | パス 7。クラスタごとのライトリストをコンピュートで作る。出力はクラスタごとの数と番号の並び（1 クラスタあたりの上限 `MAX_LIGHTS_PER_CLUSTER`）と、上限を超えて捨てた数のカウンタ。毎フレームの最初にカウンタを 0 にする |
| RenderPipeline | `RenderPipeline/Passes/TransparentPass.h/.cpp` | `SDEngine::RenderPipeline::AddTransparentPass()`、`SortTransparentBackToFront()` | パス 13。Surface Type が Transparent の描画項目を、物体の中心のカメラからの距離で奥から手前へ並べ、Forward+（クラスタのライトリスト）、Premultiplied Alpha（`ONE`、`INV_SRC_ALPHA`）で Scene Color に描く（D-RND-04）。深度は読み、書かない。並べ替えの配列は使い回す（毎フレームの確保をしない） |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（足す） | — | PunctualLights のスタブを、クラスタのライトリストを読む形に置き換える |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（足す） | — | パス 7 を GBuffer のあと、Deferred Lighting の前に、パス 13 を Deferred Lighting のあと、Tonemap の前に登録する |
| RenderPipeline | `RenderPipeline/LightingStats.h` | `SDEngine::RenderPipeline::LightingStats` | 読み戻した、上限を超えて捨てたライトの数（フレーム・イン・フライトの数だけ遅れて読む）。テストとログが読み、Material / Lighting のデバッグ表示（FR-DBG-07）の Lighting パネルが読み取り専用の値として出す |
| RenderGraph | `RenderGraph/RenderGraphResources.h`（足す） | `BufferHandle`、`BufferDesc`、`RenderGraphBuilder::Create(BufferDesc)`、`Read(BufferHandle, Access)`、`Write(BufferHandle, Access)`、`RenderGraphContext::GetBuffer()`、`GetUavIndex()` | RenderGraph にバッファの一時リソースを足す（ライトリストとカウンタ）。バリアと寿命はテクスチャと同じ仕組み（FR-RG-02、FR-RG-04）で扱う |
| RenderHardwareInterface | `RenderHardwareInterface/CommandList.h/.cpp`（足す） | `UavBarrier()`、`ClearUavUint()` | カウンタを 0 にする命令と、UAV のバリア |
| シェーダ | `Runtime/Shaders/ClusterGrid.hlsli` | `ComputeClusterIndex`、`ComputeClusterBounds` | CPU と同じ式 |
| シェーダ | `Runtime/Shaders/ClusteredLightCulling.hlsl` | `CSMain` | クラスタの AABB（ビュー空間）とライトの範囲（Point は球、Spot は円錐を囲む球）の交差でリストを作る。上限を超えた数をカウンタに `InterlockedAdd` で足す |
| シェーダ | `Runtime/Shaders/ClusteredLighting.hlsli` | `AccumulatePunctualLights`、`DistanceAttenuation`、`SpotAttenuation` | クラスタのライトリストを読んで Point / Spot を足す。減衰は逆 2 乗に、Range で 0 へ落とす窓関数を掛ける（URP、HDRP と同じ考え方）。Spot は円錐の角度の縁で滑らかに 0 へ落とす（Inner Spot Angle から Spot Angle のあいだで落とす。URP と同じ式。決めたこと 7）。Deferred Lighting と Transparent とトゥーン（FR-TOON-03）が共有する |
| シェーダ | `Runtime/Shaders/Transparent.hlsl` | `VSMain`、`PSMain` | 透明の Lit マテリアル。BRDF は `Brdf.hlsli`、環境光は IBL のスタブ（FR-RND-01）。出力の色にアルファを掛けて書く（Premultiplied） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ClusterGridTests.cpp` | — | 対数の奥行きの分割、クラスタの境界、減衰の式（Range で 0）、透明物の並べ方の CPU テスト |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ClusteredLightCullingTests.cpp` | — | CPU 参照で求めたクラスタごとのライトの集合と、GPU のリストを読み戻して比べる（doctest の GPU のテスト。D-TST-11） |
| テストシーン | `Tests/Scenes/test_clustered_lights.scene` | — | 40_検証 §3.8 の表のとおり。平面と箱を並べた場に、固定のシードで位置と色を決めた Point / Spot を合わせて 1024 灯置き、Premultiplied Alpha の透明の板を数枚重ねる。カメラは固定。1 クラスタあたりの上限を超えない配置にする。シーンのファイルは `Tools/MakeClusteredLightsScene.ps1`（シードを引数で受ける）で作り、作ったファイルを Git に入れる（D-TST-09） |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- `test_clustered_lights` は 40_検証 §3.8 の表にすでにある。マニフェスト（FR-TST-04）に項目を足す。
- 上限を超えて捨てた数は、読み戻してテストとログで見られるようにする。Rendering Debugger への表示は、Material / Lighting のデバッグ表示（FR-DBG-07）で行う。

### 手順

1. `ClusterGrid`（CPU）と `ClusterGridTests` の分割と境界のテストを先に書いて通す（下の 1）。`DistanceAttenuation` の CPU の版と、透明物の並べ方の関数も同じファイルのテストで通す。
2. `Scene::Light` に Range、Spot Angle、Inner Spot Angle（決めたこと 7）を足し、型情報と C# の生成物を作り直す。`RenderLight` に写す。FR-INS-05 の UI テストの期待に、Point / Spot のときの行を足す。
3. RenderGraph にバッファの一時リソースを足し、FR-RG-02 と FR-RG-04 のテストにバッファの場合を足す。
4. `PunctualLightBuffer`、`ClusteredLightCulling.hlsl`、`AddClusteredLightCullingPass` を作り、`ClusteredLightCullingTests` を通す（下の 2）。
5. `ClusteredLighting.hlsli` を作り、Deferred Lighting の PunctualLights のスタブを置き換える。
6. `TransparentPass` と `Transparent.hlsl` を作る。
7. `Tools/MakeClusteredLightsScene.ps1` で `test_clustered_lights.scene` を作り、ヘッドレス実行で候補を作る。捨てた数が 0 であることをログで確かめる。
8. `--count-allocations` で毎フレームのヒープ確保が 0 であることを確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/ClusterGridTests.cpp
TEST_CASE("cluster depth slices are logarithmic between near and far")
{
    const SDEngine::RenderPipeline::ClusterGrid grid({.near = 0.3f, .far = 1000.0f});
    CHECK(grid.GetSliceNear(0) == doctest::Approx(0.3f));
    CHECK(grid.GetSliceFar(23) == doctest::Approx(1000.0f));
    for (uint32_t slice = 0; slice < 23; ++slice)
    {
        // 対数の分割では、隣り合う境界の比が一定
        CHECK(grid.GetSliceFar(slice + 1) / grid.GetSliceFar(slice) == doctest::Approx(grid.GetSliceFar(1) / grid.GetSliceFar(0)));
    }
}

TEST_CASE("distance attenuation reaches zero at the light range")
{
    CHECK(DistanceAttenuation(/*distance*/ 5.0f, /*range*/ 5.0f) == 0.0f);
    CHECK(DistanceAttenuation(1.0f, 100.0f) == doctest::Approx(1.0f).epsilon(1e-3));  // 窓関数がほぼ 1 の所は逆 2 乗
}

TEST_CASE("transparent items are sorted back to front by the distance of their centers")
{
    // 距離 3、10、1 の 3 つを並べると 10、3、1 の順になる。同じ距離は登録の順を保つ
}

// Tests/Runtime.Tests/RenderPipeline/ClusteredLightCullingTests.cpp
TEST_CASE("GPU cluster light lists equal the CPU reference for the clustered lights scene")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    const RenderScene scene = MakeClusteredLightsScene(FIXED_SEED);  // test_clustered_lights と同じ生成の式
    const ClusterLightLists gpu_lists = RunClusteredLightCulling(gpu, scene);
    const ClusterLightLists cpu_lists = BuildClusterLightListsOnCpu(scene);
    uint32_t mismatched_clusters = 0;
    for (uint32_t cluster = 0; cluster < CLUSTER_COUNT; ++cluster)
    {
        if (ToSortedSet(gpu_lists[cluster]) != ToSortedSet(cpu_lists[cluster])) { ++mismatched_clusters; }
    }
    CHECK(mismatched_clusters == 0);
    CHECK(gpu_lists.dropped_light_count == 0);
    CHECK(gpu.GetDebugMessageCount() == 0);
}
```

- CPU 参照と GPU で、境界の上のライトの判定が浮動小数の差で分かれることがある。分かれたクラスタは、ライトの範囲とクラスタの AABB の距離を出して原因を見る（許容の仕組みは足さない。「実装で確かめること」）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| `test_clustered_lights` の画像テスト | ヘッドレス実行（FR-TST-01）で描き、候補（`Tests/Images/test_clustered_lights.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする（`--gpu-validation`） | `Build/test-results.txt`、`Tests/Images/manifest.json` の候補の行 |
| （補助）クラスタの割り当て | `ClusteredLightCullingTests`。`test_clustered_lights` で捨てた数が 0 であることも確かめる（doctest の GPU のテスト。D-TST-11） | `Build/test-results.txt` の該当行 |
| （補助）分割、減衰、並べ方 | `ClusterGridTests`（L1） | `Build/test-results.txt` の該当行 |
| （D-TST-12）前のテストシーンの候補画像 | 前のシーンには Point / Spot ライトも透明物も無いので、絵は変わらない。前のシーンの候補のまま PASS することを確かめる | `Build/test-results.txt` の L2 の行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。`--count-allocations`） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）、固定露出と暫定トーンマップ（FR-RND-02。コンピュートの PSO と `GpuTestContext`）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）、基本コンポーネントの Inspector 表示（FR-INS-05。Light の項目）
- テストシーンの一覧（FR-TST-04）、トランジェントリソースのエイリアス（FR-RG-04）

### 実装で確かめること

- Range、Spot Angle の型情報の名前（Unity の Light のシリアライズ名を Unity のファイルで確かめ、`m_` を除いて付ける。D-ENG-61 (7)。手順は決めたこと 8）。
- 1 クラスタあたりの上限（`MAX_LIGHTS_PER_CLUSTER`）の値。`test_clustered_lights` の配置で 1 クラスタに入る最大の数を測ってログに書き、それより大きい 2 の冪にする。
- Spot の円錐とクラスタの交差を、円錐を囲む球で判定したときに、リストが長くなりすぎないか（長いときは円錐の判定に替える。CPU 参照も同じ式に替える）。
- Point / Spot の光の単位（lm / cd）から放射の値への変え方（Point は lm を 4π で割って cd にする。HDRP と同じ式で、出典をコメントに書く）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_clustered_lights` は、平面と箱を並べた単純な場に、固定のシードで位置と色を決めた Point / Spot を合わせて 1024 灯置き、Premultiplied Alpha の透明の板を数枚重ねる。カメラは固定。
2. クラスタの奥行きは、対数で 24 に分ける（near と far はカメラの値）。
3. 1 クラスタあたりのライトに上限を持ち、超えたライトは捨てて、超えた数を Rendering Debugger で数えられるようにする。`test_clustered_lights` は超えない配置にする。
4. Point / Spot の減衰は、逆 2 乗に Range で 0 へ落とす窓関数を掛ける（URP、HDRP と同じ考え方）。
5. 透明物は、物体の中心のカメラからの距離で、奥から手前へ並べる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

6. 自己解決（D-PH-31）: Point と Spot の Intensity は lm で持つ（FR-INS-05 の `LightIntensityUnits` と同じ。D-CNV-04 の lm / cd のうち lm）。描画のときに cd に変える関数を 1 か所に置き、Point は lm / 4π、Spot も HDRP の Reflector を切ったときと同じ lm / 4π にする（円錐の角度を変えても明るさが変わらない）。cd で持つ選択は、要るようになったら Light に単位の enum を後ろに足して広げる（D-ENG-62 (1)）。理由: 今ある Inspector の単位の表と食い違わず、単位を選べる形もあとから足せる。
7. 自己解決（D-PH-31）: Inner Spot Angle も持ち（URP の Light と同じ）、既定値は Unity と同じ Range 10 m、Spot Angle 30°、Inner Spot Angle 21.80208°。範囲は Range 0 以上、Spot Angle 1〜179°、Inner Spot Angle 0〜179°（描くときに Spot Angle 以下に切る）。並びは Unity の Light の Inspector と同じ（Type の下に Range、Spot のときだけ角度の 2 行）。値は `Scene::Light` のフィールドの初期値と型情報の `meta`（min、max）に置く。理由: Unity のシーンの値をそのまま写せ、変えるときも 1 か所で済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

8. 「Unity のファイルで確かめる」の手順は、固定露出と暫定トーンマップ（FR-RND-02）の決めたこと 5 に従う（docs に書いてある名前と値を正とし、無いものはこの PC の Unity 6000.6.10f1 のインストール先のファイルを読んで確かめ、確かめられないときは docs の値で進めて報告に書く）。
