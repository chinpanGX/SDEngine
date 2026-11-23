# FR-GI-06 スキニングメッシュの BLAS 更新

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2）、D-TOON-08、D-RND-01（パス 0）、D-TST-11、[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_skinning_pose`、[coding-style](../../rules/coding-style.md) から作った。スキニングのパスとポーズの版の番号は「スキニング（glTF の skin 変形）」（FR-TOON-05。`SkinningPass`、`SkinVerticesOnCpu()`）と「アニメーション中のスキニング実行」（FR-ANIM-03。`SkinnedVertexHistory`）、BLAS と TLAS と CPU のレイキャストは「DXR 基盤とレイクエリ影」（FR-GI-01。`RaytracingScene`、`ReferenceRaycaster`）の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

1. ポーズを変えたとき、BLAS の更新回数がちょうど 1 増え、ポーズが同じなら増えない（決定的な値）。
2. 01 の「ポーズを変えたあと、RT の影が新しいポーズに追従する」は、暫定値（案）「変えたポーズの CPU のメッシュに対するレイキャストの影のマスクと、RT の影のマスクの不一致が 1% 以下」で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)。スキニングの GPU と CPU の差の大きさは測らないと分からない）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/RaytracingScene.h/.cpp`（変える） | `RaytracingScene::SkinnedBlas`、`GetBlasUpdateCount()` | スキニングしたメッシュの描画データ（`SkinnedMeshInstance`。FR-TOON-05）ごとに BLAS を 1 つ持つ（決めたこと 2）。初めて見たときは、変形後の頂点バッファ（`SkinnedVertexHistory` の今のバッファ。FR-ANIM-03）から `ALLOW_UPDATE | PREFER_FAST_BUILD` で構築する。ポーズの版の番号が前に BLAS を作ったときと違うフレームだけ、refit（`PERFORM_UPDATE`）を 1 回積み、更新の回数を数える（決めたことの 1）。回数はインスタンスごとに持ち、`GetBlasUpdateCount(instance)` で読める。TLAS のインスタンスは、スキニングの BLAS を指す |
| RenderPipeline | `RenderPipeline/Passes/BlasUpdatePass.h/.cpp` | `SDEngine::RenderPipeline::BlasUpdatePass` | RenderGraph のパス（compute のキュー。名前は `BlasUpdate`）。スキニングのパス（パス 0）の出力の頂点バッファを読み、BLAS を refit する。ポーズが変わらないフレームは、パスを登録しない（FR-TOON-05 の「ポーズが変わったときだけ実行」と同じ判定を使う） |
| RenderPipeline | `RenderPipeline/DeferredRenderer.cpp`（足す） | — | `BlasUpdatePass` を `SkinningPass` のあと、TLAS の構築の前に登録する |
| RenderHardwareInterface | `RenderHardwareInterface/AccelerationStructure.cpp`（足す） | 頂点バッファを UAV から読む BLAS の入力 | スキニングの出力（UAV で書いたバッファ）を、BLAS の入力（`NON_PIXEL_SHADER_RESOURCE`）に遷移して使う。遷移は RenderGraph のバリアの自動決定（FR-RG-02）に任せる |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinnedBlasTests.cpp` | — | 受け入れ条件 1、2。`test_skinning_pose` のモデルとポーズを使う（値を測る L2 なので doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/Common/ReferenceRaycaster.h/.cpp`（FR-GI-01 で作ったもの。足す） | `ReferenceRaycaster::AddMesh()` | `SkinVerticesOnCpu()`（FR-TOON-05）で変形した三角形を足して、影のマスクを求める（受け入れ条件 2 の比較先） |

- 許容値は `Tests/tolerances.json` に `rt_shadow_skinned_vs_cpu`（0.01。暫定）を足す（§3.9 の変更履歴に書く）。

### 手順

1. `SkinnedBlasTests` の受け入れ条件 1（下の 1）を先に書いて失敗を確かめる。
2. `RaytracingScene` にスキニングの BLAS と更新の回数を足し、`BlasUpdatePass` を作る。受け入れ条件 1 を通す。
3. `ReferenceRaycaster::AddMesh()` を足し、受け入れ条件 2（下の 2）を回して値と refit の時間を記録する。
4. 歩行のアニメーションを再生したまま 300 フレーム回し、Debug Layer と GPU-Based Validation のエラーが 0 であることを確かめる（毎フレーム refit する場合）。
5. `--count-allocations` で毎フレームのヒープ確保が 0 であることを確かめる。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/SkinnedBlasTests.cpp
TEST_CASE("the skinned BLAS is updated exactly once per pose change")  // 受け入れ条件 1
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    SkinnedSceneFixture fixture(gpu, "test_skinning_pose");  // 同梱のモデルを置いたシーンを読み、ECS と描画を回す
    const auto instance = fixture.FirstSkinnedInstance();

    fixture.RenderFrames(3);
    const uint64_t before = fixture.Raytracing().GetBlasUpdateCount(instance);
    fixture.RenderFrames(3);  // ポーズは同じ
    CHECK(fixture.Raytracing().GetBlasUpdateCount(instance) == before);

    fixture.SetBoneRotation("leftLowerArm", SDEngine::Quaternion::FromAxisAngle({0.0f, 0.0f, 1.0f}, 0.5f));
    fixture.RenderFrames(1);
    CHECK(fixture.Raytracing().GetBlasUpdateCount(instance) == before + 1);
    fixture.RenderFrames(3);  // 変えたあとは同じポーズ
    CHECK(fixture.Raytracing().GetBlasUpdateCount(instance) == before + 1);
    CHECK(gpu.GetDebugMessageCount() == 0);
}

TEST_CASE("the ray traced shadow follows the new pose within 1% of the CPU skinned mesh (provisional)")  // 受け入れ条件 2
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    SkinnedSceneFixture fixture(gpu, "test_skinning_pose");
    fixture.SetBoneRotation("leftUpperArm", SDEngine::Quaternion::FromAxisAngle({0.0f, 0.0f, 1.0f}, 1.2f));  // 腕を上げる
    fixture.RenderFrames(1);
    const ShadowMaskImage gpu_mask = fixture.ReadRayTracedShadowMask(512, 512);

    ReferenceRaycaster cpu(fixture.StaticScene());
    cpu.AddMesh(SkinVerticesOnCpu(fixture.Model(), fixture.CurrentBoneMatrices()));
    const ShadowMaskImage cpu_mask = cpu.ComputeShadowMask(gpu_mask.world_positions, fixture.SunDirection());
    const float mismatch = CountMismatchedPixels(gpu_mask, cpu_mask) / static_cast<float>(gpu_mask.CountGeometryPixels());
    LogInfo("skinned rt shadow vs cpu mismatch: {:.5f}, refit {:.3f} ms", mismatch, fixture.LastPassTimeMs("BlasUpdate"));
    CHECK(mismatch <= GetTolerance("rt_shadow_skinned_vs_cpu"));  // 0.01（暫定）
}
```

- `test_skinning_pose` には地面と太陽がある前提で書いた（決めたこと 3）。
- ボーンの名前は VRM の humanoid の名前（`leftLowerArm` など）。`SetBoneRotation` は FR-TOON-06 のポーズの編集と同じ経路（ボーンのエンティティの Transform を変える）を使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ポーズを変えると更新回数が 1 増え、同じなら増えない | `SkinnedBlasTests`: 同じポーズで数フレーム描いて回数が変わらないこと、ポーズを 1 回変えて回数がちょうど 1 増えることを確かめる。refit も 1 回と数える | `Build/test-results.txt` の該当行 |
| 2. CPU のメッシュの影との不一致 ≤ 1%（暫定） | 同じテストで、ポーズを変えたあとの RT の影のマスクを読み戻し、CPU でスキニングしたメッシュへのレイキャストの結果と比べ、不一致の割合を記録する。refit での Trace の時間も記録する | `Build/test-results.txt` の該当行と、`Build/test-log.txt` の値 |
| Debug Layer のエラーと警告が 0 | テストの `GetDebugMessageCount() == 0` | `Build/test-log.txt` |
| （D-TST-12）前のテストシーンの候補画像 | 画面に出るのは SCGI を入れたシーンの GI だけで、`test_skinning_pose` と `test_toon_*` に SCGI は入れていないので変わらない（扱い (1)） | `Build/test-results.txt` の L2 の行 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release。アニメーション中の毎フレームの refit を含む） | `Build/test-results.txt` |

### 先に要るもの

- DXR 基盤とレイクエリ影（FR-GI-01）
- スキニング（glTF の skin 変形）（FR-TOON-05）、アニメーション中のスキニング実行（FR-ANIM-03。ポーズが変わったときだけ実行する仕組み）
- ポーズの編集と保存（FR-TOON-06。ボーンの回転を変える経路）
- Render Graph のパス登録（FR-RG-01）
- テストシーンの一覧（FR-TST-04。`test_skinning_pose`）

### 実装で確かめること

- refit を何回も重ねたとき（歩行を 1 分再生したあと）、Trace の時間が延びるか（BLAS の質が落ちるか）。延びるときは、決めたこと 4 の作り直しの間隔を足す。
- VRM のメッシュのうち、スキニングしないもの（髪の一部など）を、静的な BLAS として扱えているか。
- BlendShape（表情）で頂点が動くとき、ポーズの版の番号が進むか（進まなければ、BLAS が古いままになる）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. BLAS の更新は refit（`PERFORM_UPDATE`）で始め、受け入れ条件 2 の値と Trace の時間を記録する。refit でも作り直しでも、更新回数は 1 と数える。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

2. 自己解決（D-PH-31）: BLAS は、スキニングしたメッシュの描画データ（`SkinnedMeshInstance`）ごとに 1 つ持ち、そのメッシュのプリミティブはすべて同じ BLAS のジオメトリにする。「更新回数」はこの BLAS ごとに数える。理由: VRM のメッシュはプリミティブが多いので、1 回のポーズの変更が 1 回の更新に対応し、受け入れ条件 1 の「ちょうど 1」の意味がはっきりする。
3. 自己解決（D-PH-31）: 受け入れ条件 2 は `test_skinning_pose` の配置に、`test_rt_shadow`（FR-GI-01 の決めたこと 6）と同じ地面と Directional Light がなければ、テストの中で地面と太陽を足して描く（シーンのファイルは変えず、`test_skinning_pose` の候補画像を変えない）。理由: D-TST-12 の (1) のまま、比べる影を地面に落とせる。
4. 自己解決（D-PH-31）: refit を重ねたときの作り直しは、最初は行わない。実装で確かめることで Trace の時間が 暫定値 20% 以上延びたら、refit 暫定値 300 回ごとに作り直す（`kSkinnedBlasRebuildInterval`）。作り直しも更新回数は 1 と数える（決めたことの 1）。理由: 測ってから足せ、足すときも定数 1 つと分かれ目 1 つで済む。
