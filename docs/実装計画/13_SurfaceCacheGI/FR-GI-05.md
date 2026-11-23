# FR-GI-05 SCGI オーバーライドの項目

| 項目 | 内容 |
|---|---|
| まとまり | [13 SurfaceCacheGI](../13_SurfaceCacheGI.md) |
| 仕様書 | [15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §2、§3.5）、D-GI-05、D-VOL-02、D-VOL-03、D-VOL-10、D-TST-04、D-PH-15（Patch Budget の意味、Custom のときだけ使う欄）、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[25_Inspector](../../仕様書/エディタ/25_Inspector.md)、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。オーバーライドの書き方とブレンドのテストは「Volume のコア」（FR-VOL-01。`VolumeParameter<T>`、`VolumeBlendTests`）、Inspector の ViewModel とその UI 自動化は「Volume の Inspector」（FR-INS-06）、パスの省略は「無効な効果のパス省略」（FR-VOL-04）、プリセットは FR-GI-04 の `GetQualityPreset()` の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

ブレンドは D-TST-04 の「Volume のブレンド（CPU）: 期待値との差 ≤ 1e-5」を使う（D-GI-05 のとおり GI オーバーライドは Volume のオーバーライドの 1 つなので、D-VOL-03 の式でブレンドされる）。Inspector に出ることは、

- (a) Reflection の出力に 9 項目（D-GI-05 の 8 項目 ＋ Patch Budget）の名前がそろう（集合の一致）、
- (b) Inspector の ViewModel に 9 項目が並ぶ（ViewModel テスト）、

で判定する。画面に出ることは、UI 自動化（FlaUI。`Tests/Editor.UiTests/`、L2。画素は比べない）で確かめる。

項目: State、Intensity、Quality、Size、Distance Fallback、Sample Count、Warm-up Sample Multiplier、Temporal Smoothing、拡張として Patch Budget。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h/.cpp`（変える） | `SDEngine::RenderPipeline::SurfaceCacheGlobalIllumination` | FR-GI-03 の 5 項目に、Intensity、Quality、Warm-up Sample Multiplier、Patch Budget を足して 9 項目にそろえる。並びは仕様書の項目の順。項目は `VolumeParameter<T>`（FR-VOL-01）で持ち、型情報（Reflection）に名前を Unity と同じにして登録する（D-GI-05。型情報の名前は Unity のシリアライズ名から `m_` を除いたもの。D-ENG-61 (7)）。型、範囲、既定値は決めたこと 4（と FR-GI-03 の決めたこと 8）。Unity 6.7 は調べない（決めたこと 10）。Size、Sample Count、Distance Fallback の欄は、Quality が Custom でないとき Inspector で無効にする（型情報の表示の条件で。決めたことの 2。書き方は決めたこと 5） |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheSettings.h/.cpp` | `SDEngine::RenderPipeline::SurfaceCacheSettings`、`ResolveSurfaceCacheSettings()` | ブレンド後のオーバーライドと Quality プリセット（FR-GI-04）から、パスが使う値（最小セル、Sample Count、容量、Distance Fallback、Intensity、Warm-up Sample Multiplier、Temporal Smoothing、Patch Budget）を決める。Quality が Custom のときだけ欄の値を使い、ほかのときは §3.5 の表の値を使う。Size から最小セルを求める式は決めたこと 6、Custom でないときの Size は §3.5 の表の Size（決めたこと 9）。GPU を使わない |
| RenderPipeline | `RenderPipeline/SurfaceCache/SurfaceCacheFeature.cpp`（変える） | — | 毎フレーム VolumeStack から値を読み、`ResolveSurfaceCacheSettings()` の結果をキャッシュとパスに渡す。容量が変わったらキャッシュを作り直す。State が Disabled なら SCGI のパスを入れない（「無効な効果のパス省略」FR-VOL-04。キャッシュの中身は残す。決めたこと 7） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheSchedulePass.cpp`（FR-GI-03 で作ったもの。変える） | — | Trace するパッチの数を Patch Budget で打ち切る（FR-GI-03 の `kDefaultPatchBudget` を置き換える。決めたことの 3） |
| RenderPipeline | `RenderPipeline/SurfaceCache/Passes/SurfaceCacheTracePass.cpp`（変える） | — | サンプル数 n が少ないパッチ（決めたこと 8）は、Sample Count × Warm-up Sample Multiplier 本のレイを飛ばす |
| RenderPipeline | `RenderPipeline/Passes/DeferredLightingPass.cpp`（変える） | — | 間接拡散に Intensity を掛ける |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SurfaceCacheOverrideTests.cpp` | — | ブレンドの CPU テスト（≤ 1e-5）と (a)。`ResolveSurfaceCacheSettings()` が Custom のときだけ欄の値を使うことも確かめる |
| テスト | `Tests/Editor.Tests/Inspector/SurfaceCacheOverrideViewModelTests.cs` | — | (b)。型情報から作った Inspector の ViewModel に 9 項目が並ぶ。Custom でないとき 3 つの欄が無効になる |
| テスト | `Tests/Editor.UiTests/Inspector/SurfaceCacheOverrideUiTests.cs` | — | Volume の Inspector に Surface Cache Global Illumination を足し、9 項目の要素がそろうことを FlaUI で確かめる（画素は比べない） |

- 型情報と C# の生成物、リポジトリの `schema.json` は、`Tools/sd.ps1 protocol` で書き直す（D-EDT-20。FR-VOL-01 の決めたこと 6 と同じ）。
- FR-GI-03 で作った `kDefaultPatchBudget` と、5 項目の既定値は、ここで決めた値に置き換える（同じ値なら定数を消すだけ）。

### 手順

1. 9 項目の型、範囲、既定値は、決めたこと 4（と FR-GI-03 の決めたこと 8）の値で作る。Unity 6.7 のドキュメントは調べない（実装者はブラウザを使えない。決めたこと 10）。コードのコメントには「暫定（FR-GI-05 の決めたこと 4）」と書き、値を [実装で確定すること](../../仕様書/実装で確定すること.md) の行に記録する。
2. `SurfaceCacheOverrideTests`（下の 1〜3）を先に書いて失敗を確かめる。
3. 4 項目を足し、表示の条件を付け、型情報と C# の生成物を作り直す。
4. `ResolveSurfaceCacheSettings()` を作り、Schedule と Trace と Deferred Lighting に値をつなぐ。
5. `SurfaceCacheOverrideViewModelTests`（下の 4）と `SurfaceCacheOverrideUiTests` を通す。
6. FR-GI-04 の `SurfaceCacheAccuracyTests` が変わらず通ることを確かめる（既定の Quality が Medium のまま）。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/SurfaceCacheOverrideTests.cpp
TEST_CASE("surface cache override blends with the Volume formula within 1e-5")
{
    using namespace SDEngine::RenderPipeline;
    // Global（priority 0、Intensity 1、Temporal Smoothing 0.9）と、
    // カメラが blendDistance の中で t = 0.36 になる Local（priority 1、Intensity 2、Temporal Smoothing 0.5）
    const VolumeStack stack = BlendForTest(MakeGlobalAndLocalSurfaceCacheVolumes(), /*camera=*/{0.0f, 0.0f, 0.0f});
    const auto& gi = stack.Get<SurfaceCacheGlobalIllumination>();
    CHECK(gi.intensity.value == doctest::Approx(1.0f + (2.0f - 1.0f) * 0.36f).epsilon(1e-5));
    CHECK(gi.temporal_smoothing.value == doctest::Approx(0.9f + (0.5f - 0.9f) * 0.36f).epsilon(1e-5));
    CHECK(gi.quality.value == SurfaceCacheQuality::High);  // enum は t > 0 で置き換え（D-VOL-04）
}

TEST_CASE("reflection lists exactly the nine surface cache items")  // (a)
{
    const auto* info = SDEngine::TypeRegistry::Get().FindVolumeOverride("SurfaceCacheGlobalIllumination");
    REQUIRE(info != nullptr);
    std::set<std::string> names;
    for (const auto& field : info->fields)
    {
        names.insert(field.name);
    }
    CHECK(names == std::set<std::string>{"state", "intensity", "quality", "size", "distanceFallback", "sampleCount",
                                         "warmUpSampleMultiplier", "temporalSmoothing", "patchBudget"});
}

TEST_CASE("only the Custom quality uses the size, sample count and distance fallback fields")
{
    using namespace SDEngine::RenderPipeline;
    SurfaceCacheGlobalIllumination gi;
    gi.size.value = 32.0f;
    gi.sample_count.value = 8.0f;
    gi.distance_fallback.value = true;
    gi.quality.value = SurfaceCacheQuality::Low;
    CHECK(ResolveSurfaceCacheSettings(gi).sample_count == 1);  // §3.5 の Low
    CHECK(ResolveSurfaceCacheSettings(gi).distance_fallback == false);
    gi.quality.value = SurfaceCacheQuality::Custom;
    CHECK(ResolveSurfaceCacheSettings(gi).sample_count == 8);
    CHECK(ResolveSurfaceCacheSettings(gi).min_cell_size == doctest::Approx(32.0f / 256.0f));  // 決めたこと 6
    CHECK(ResolveSurfaceCacheSettings(gi).distance_fallback == true);
}
```

```csharp
// Tests/Editor.Tests/Inspector/SurfaceCacheOverrideViewModelTests.cs
[Fact]
public void SurfaceCacheOverrideListsNineItemsAndDisablesPresetFieldsUnlessCustom()  // (b)
{
    var inspector = VolumeInspectorTestFactory.CreateWithOverride("SurfaceCacheGlobalIllumination", quality: "Medium");
    var fields = inspector.Overrides.Single().Fields;
    Assert.Equal(new[] { "State", "Intensity", "Quality", "Size", "Distance Fallback", "Sample Count",
                         "Warm-up Sample Multiplier", "Temporal Smoothing", "Patch Budget" },
                 fields.Select(field => field.DisplayName));
    Assert.All(fields.Where(field => field.Name is "size" or "sampleCount" or "distanceFallback"),
               field => Assert.False(field.IsEnabled));
    inspector.SetEnum("SurfaceCacheGlobalIllumination", "quality", "Custom");
    Assert.All(fields.Where(field => field.Name is "size" or "sampleCount" or "distanceFallback"),
               field => Assert.True(field.IsEnabled));
}
```

- 表示名は、型情報の名前から FR-INS-03 の決まり（キャメルケースを単語に分けて先頭を大文字）で作る。「Warm-up Sample Multiplier」のように決まりで作れない名前は、型情報の `displayName` の meta で与える（実装で確かめること）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ブレンド ≤ 1e-5 | `SurfaceCacheOverrideTests`（L1）: Global と Local の重なりで、各項目のブレンド後の値を D-VOL-03 の式の期待値と比べる | `Build/test-results.txt` の該当行 |
| (a) Reflection の 9 項目 | 同じテストで、型情報の出力の項目名の集合が 9 項目と一致する | 同上 |
| (b) ViewModel の 9 項目 | `SurfaceCacheOverrideViewModelTests`（xUnit） | `Build/test-results.txt` の該当行 |
| 画面に出る | `SurfaceCacheOverrideUiTests`（L2） | `Build/test-results.txt` の UI 自動化の行 |
| （補助）Custom のときだけ欄を使う | `SurfaceCacheOverrideTests` の 3 つ目 | `Build/test-results.txt` の該当行 |
| （非機能）毎フレームのヒープ確保 0 | NFR-11 のテスト（Release） | `Build/test-results.txt` |

### 先に要るもの

- SCGI のキャッシュ本体（FR-GI-03）、SCGI の Resolve とライティング合成（FR-GI-04。Quality プリセット）
- Volume のコア（FR-VOL-01）、Volume の Inspector（FR-INS-06）、無効な効果のパス省略（FR-VOL-04）
- コンポーネントの型情報（Reflection）登録（FR-ECS-05）、型情報からの自動表示（FR-INS-03）

### 実装で確かめること

- 型情報の表示の条件（`visibleIf` のほかに、無効にする `enabledIf` が FR-INS-03 にあるか）。無ければ決めたこと 5 の形で足す。
- 決めたこと 4 の暫定の型と範囲で、Inspector の操作（Size の単位 m、Sample Count と Patch Budget を整数に丸めること）が分かりにくくないか。整数の項目は、決めたこと 4 のとおり ClampedFloat で持って丸める。Unity 6.7 の値との突き合わせは、最後の人の確認で行う（決めたこと 10）。
- Quality を Custom から ほかに変えたとき、欄に入っていた値が残るか（Unity と同じく残す）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 各項目の型、範囲、既定値は、着手時に Unity 6.7 の SCGI の型と範囲と既定値を調べて合わせる。分からないものは §3.5 の Medium の値を既定にし、[実装で確定すること](../../仕様書/実装で確定すること.md) の行に記録する。（2026-11-23 に決めたこと 10 で改めた。調べずに決めたこと 4 の値で作る）
2. Quality が Custom のときだけ、Size、Sample Count、Distance Fallback の欄の値を使う。ほかのときは §3.5 の表の値を使い、Inspector では欄を無効にする（型情報の表示の条件で）。
3. Patch Budget は、1 フレームに Trace するパッチの数の上限とする（容量（§3.5）とは別の項目）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

4. 自己解決（D-PH-31）: 決めたことの 1 で Unity の値が分からなかったときの暫定の型と既定値は、FR-GI-03 の 5 項目（決めたこと 8）に加えて、Intensity = MinFloat（最小 0、既定 1）、Quality = Enum（Low / Medium / High / Custom。既定 Medium）、Warm-up Sample Multiplier = ClampedFloat（1〜8、既定 4）、Patch Budget = ClampedFloat（1024〜262144、既定 16384）。Sample Count と Patch Budget は D-VOL-02 に整数の型が無いので ClampedFloat で持ち、`ResolveSurfaceCacheSettings()` で整数に丸める。理由: 新しい Volume のパラメータの型を足さずに作れ、整数の型を足すときも `ResolveSurfaceCacheSettings()` の丸めを外すだけで済む。
5. 自己解決（D-PH-31）: 「Custom でないとき欄を無効にする」は、型情報の meta に `enabledIf: {field: "quality", equals: "Custom"}` を足して表す（`visibleIf` と同じ書き方）。FR-INS-03 の表示の条件に `enabledIf` が無ければ、この要件で足す（無効の欄は表示はするが編集できない）。理由: 隠すのではなく無効にする仕様に合い、ほかのオーバーライドも同じ meta で使える。
6. 自己解決（D-PH-31）: Custom のときの最小セルは Size / 256（D-GI-03 の Size 64 m、最小セル 0.25 m の比。Custom でないときも同じ式。決めたこと 9）とし、段は 4 のまま、段ごとにセルを 2 倍にする。容量は Custom のときも §3.5 の Medium の 2^18 を使う（容量の欄は持たない）。理由: 欄を増やさずに Size の意味が決まり、容量の欄が要るようになったら `SurfaceCacheSettings` に足すだけで済む。
7. 自己解決（D-PH-31）: State が Disabled のときはパスを入れず、キャッシュの中身は残す（次に Enabled にしたとき続きから使う）。中身を消すのは Reset Cache（FR-LGT-02）と容量の変更だけ。理由: 切り替えでの再収束を避けられ、消す操作が 1 か所に決まる。
8. 自己解決（D-PH-31）: Warm-up Sample Multiplier を掛けるのは、蓄積したサンプル数 n が 暫定値 16 未満のパッチ（`kWarmUpSampleThreshold`）。理由: 新しく確保したパッチだけが早く落ち着き、境の値は定数 1 つで変えられる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

9. Custom でないときの Size は、[15_SurfaceCacheGI](../../仕様書/描画/15_SurfaceCacheGI.md) §3.5 の表の Size（Low 128 m、Medium 64 m、High 64 m）にし、最小セルはどの Quality でも Size / 256 で求める（決めたこと 6 と同じ式。FR-GI-04 の決めたこと 7）。`ResolveSurfaceCacheSettings()` は Size も返し、クリップマップの段の範囲（FR-GI-03 の決めたこと 5、9）に使う。理由: 最小セルと段の範囲の式が Custom とほかで 1 つにそろい、§3.5 の最小セルの値がそのまま出る。
10. 9 項目の型、範囲、既定値は、Unity 6.7 のドキュメントを調べずに、決めたこと 4 と FR-GI-03 の決めたこと 8 の値で作る（決めたことの 1 の「着手時に調べる」を改める）。値は [実装で確定すること](../../仕様書/実装で確定すること.md) の行に記録し、Unity の値との突き合わせは最後の人の確認で行う。理由: 実装者（Codex）はブラウザを切って起動するので調べられず、値は Volume のオーバーライドの宣言の数行で後から変えられる。
