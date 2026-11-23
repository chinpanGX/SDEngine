# FR-VOL-04 無効な効果のパス省略

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [13_Volume](../../仕様書/描画/13_Volume.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[13_Volume](../../仕様書/描画/13_Volume.md) §2、D-VOL-08）、[11_RenderGraph](../../仕様書/描画/11_RenderGraph.md)、D-ENG-37、D-ENG-52 の (2)、D-ENG-54、D-CNV-06、[coding-style](../../rules/coding-style.md) から作った。名前は 02 と 03 の作業の計画（`RenderGraph`、`RenderGraphBuilder`、`CaptureSnapshot()`（FR-RG-06）、`VolumeComponent`、`VolumeStack`、`DummyOverrideA`（FR-INS-06、FR-VOL-03））に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: 該当パスが RenderGraph に入らないことを確かめる。

要件: 効果が 0 のコンポーネント（`IsActive()` が false）は、そのパスごと飛ばす。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Volume/VolumeComponent.h`（変える） | `VolumeComponent::IsActive() const` | 効果が 0 でないかを返す仮想関数。既定は true（FR-VOL-01 で作った入口を、パスを足すかどうかの判定に使う形にする）。各オーバーライドは、URP の同じ VolumeComponent の `IsActive()` と同じ条件で上書きする（D-CNV-06。拡張の Exposure は HDRP に合わせる） |
| RenderPipeline | `RenderPipeline/Volume/VolumeStack.h`（足す） | `VolumeStack::GetComponent<T>() const`、`VolumeStack::IsActive<T>() const` | ブレンド後の値の `T` を返す（URP の `VolumeStack.GetComponent<T>()` と同じ名前）。`IsActive<T>()` は `GetComponent<T>().IsActive()`。型から入れ物を引くのは、登録の番号の配列の添字で行い、ヒープを確保しない（D-ENG-37） |
| RenderPipeline | `RenderPipeline/Volume/VolumePasses.h` | `SDEngine::RenderPipeline::AddVolumePass<T>(RenderGraph&, const VolumeStack&, std::string_view name, Setup&&, Execute&&)` | `stack.IsActive<T>()` が false なら `AddPass` を呼ばずに false を返す。true なら `RenderGraph::AddPass`（FR-RG-01）に渡して true を返す。条件は `AddPass` と同じ `requires`（D-ENG-29）。効果のパスは、このあと（FR-PP-01〜07、FR-RND-07）すべてこの関数で足す |
| RenderPipeline | `RenderPipeline/Volume/Overrides/DummyOverrideA.h/.cpp`（変える） | `DummyOverrideA::IsActive()` | テストのための条件（決めたこと 3）。URP に対応する型が無いので、この型だけの条件 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/VolumePassSkipTests.cpp` | — | 受け入れ条件 1。テストの中で `AddVolumePass<DummyOverrideA>` でテスト専用のパス（`"DummyOverridePass"`）を足し、`Compile()` のあとの `CaptureSnapshot()`（FR-RG-06。カリングされたパスも載る）にそのパスがあるかを比べる |

- テスト専用のパスはテストのコードの中で足す。製品のレンダラ（`DeferredRenderer`）には足さない。
- 「入らない」は、カリング（FR-RG-03）で消えることではなく、登録されないこと。`CaptureSnapshot()` はカリングされたパスも載せるので、スナップショットに名前が無いことで確かめる（カリングされたパスとして残ることも許さない）。
- Volume の置き場所は D-ENG-52 の (2)（`VolumeParameter` などは RenderPipeline、`Volume` コンポーネントは Scene）。
- 毎フレームの組み立てでヒープを確保しない（D-ENG-37）。`AddVolumePass` はテンプレートで、`execute` は `PassFunction`（D-ENG-54）にしまわれる。

### 手順

1. `VolumeStack::GetComponent<T>()` と `IsActive<T>()` を足す。テストを先に書く（下の 1）。
2. `DummyOverrideA::IsActive()` を上書きする（決めたこと 3 の条件）。
3. `VolumePasses.h` の `AddVolumePass<T>` を作る。テストを先に書く（下の 2、3）。
4. `Tests\RunTests.bat Debug` と `Release` を回す。毎フレームのヒープ確保（NFR-11）の行が今までどおり通ることを確かめる。

### テストコード（`Tests/Runtime.Tests/RenderPipeline/VolumePassSkipTests.cpp`）

```cpp
TEST_CASE("VolumeStack::IsActive follows the blended value of the override")
{
    VolumeStackFixture fixture;  // DummyOverrideA を持つ Global の Profile を 1 つ VolumeManager に渡す
    fixture.SetDummyFloat(0.0f);
    CHECK_FALSE(fixture.Evaluate().IsActive<DummyOverrideA>());
    fixture.SetDummyFloat(0.5f);
    CHECK(fixture.Evaluate().IsActive<DummyOverrideA>());
}

TEST_CASE("a pass of an inactive override is not registered in the render graph")  // 受け入れ条件 1
{
    VolumeStackFixture fixture;
    fixture.SetDummyFloat(0.0f);
    const VolumeStack& stack = fixture.Evaluate();

    SDEngine::RenderGraph::RenderGraph graph;
    const bool added = AddVolumePass<DummyOverrideA>(graph, stack, "DummyOverridePass",
        [](RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
        [](RenderGraphContext&) {});
    graph.Compile();
    const auto snapshot = graph.CaptureSnapshot();

    CHECK_FALSE(added);
    CHECK(std::ranges::none_of(snapshot.passes, [](const auto& pass) { return pass.name == "DummyOverridePass"; }));
}

TEST_CASE("a pass of an active override is registered in the render graph")
{
    // 上と同じ組み立てで SetDummyFloat(0.5f)。added が true で、スナップショットにパスが 1 つある
}
```

- `VolumeStackFixture` はこのファイルの中に置く（`VolumeManager` に Global の Profile を 1 つ渡してブレンドするだけ。FR-VOL-01 の `VolumeBlendTests` と同じ組み立て）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 該当パスが RenderGraph に入らない | `VolumePassSkipTests`: テスト用ダミーオーバーライド（FR-VOL-03）の効果を 0 にした Profile と 0 でない Profile で 1 フレームを組み立て、テスト専用のパスの名前が `CaptureSnapshot()` の出力にあるかを比べる（0 のときは無く、0 でないときは 1 つある）。各効果の分は、その効果の要件でテストを足す | `Build/test-log.txt` の doctest の結果 |
| （規約）毎フレームのヒープ確保 0（NFR-11）、自分のコードの警告 0 | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- Volume のコア（FR-VOL-01）、テスト用ダミーオーバーライド（FR-VOL-03）、Volume の Inspector（FR-INS-06。`DummyOverrideA` の最小の形）
- Render Graph のパス登録（FR-RG-01）、不要パスのカリング（FR-RG-03）、Render Graph 情報のデバッガ連携（FR-RG-06。`CaptureSnapshot()`）
- C++ の単体テスト（FR-TST-02）

### 実装で確かめること

- FR-VOL-01 で作った `VolumeStack` が、型から入れ物を引く方法（登録の番号か、型の名前の表か）。名前の表なら、毎フレームの引きで文字列を作らないこと（D-ENG-37）。
- `CaptureSnapshot()`（FR-RG-06）の `PassInfo` の名前の型（`std::string` か `std::string_view`）。テストの比べ方をそれに合わせる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. テスト用ダミーオーバーライド（FR-VOL-03）と、それに対応するテスト専用のパスで確かめる。各効果の分は、その効果の要件でテストを足す。
2. 各オーバーライドの `IsActive()` は、URP の各 VolumeComponent の `IsActive()` と同じ条件にする（D-CNV-06。拡張の Exposure は HDRP に合わせる）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: `DummyOverrideA::IsActive()` は、テスト用ダミーオーバーライド（FR-VOL-03）の Float のパラメータが 0 より大きいときだけ true にする（URP の Bloom の `intensity > 0` と同じ形）。Bool のパラメータは条件に使わない。理由: 実際の効果と同じ形の条件で確かめられ、条件を変えるときもこの関数だけで済む。
