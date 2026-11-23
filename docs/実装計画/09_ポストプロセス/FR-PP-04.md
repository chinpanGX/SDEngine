# FR-PP-04 カラーグレーディング効果

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、D-PP-02、D-PP-05、§3.1、§3.2）、D-VOL-12（Curve の補間）、D-ENG-52、D-ENG-53 (2)、D-ENG-59、D-ENG-62 (8)（Curve の書き方）、[13_Volume](../../仕様書/描画/13_Volume.md) §3.2（Curve の保存形式）、[40_検証](../../仕様書/品質/40_検証.md) の LUT の行、[coding-style](../../rules/coding-style.md) から作った。名前はこのまとまりの FR-PP-01（`ColorGradingLut`、`ColorGradingParameters`、`BuildColorGradingLutReference`、`AddUberPass`、`Runtime/Shaders/PostProcess/`）と、03 の作業の計画（`VolumeParameter` の Curve と Texture、`VolumeProfileLoader`）、06 の作業の計画（`GpuTestContext`、`GetTolerance`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 確定: LUT が CPU 参照実装と一致する（≤ 2/255）。

要件: Channel Mixer、Lift Gamma Gain、Shadows Midtones Highlights、Split Toning、Color Curves、Color Lookup。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ChannelMixer.h/.cpp` | `ChannelMixer` | Red / Green / Blue 出力ごとの係数 |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/LiftGammaGain.h/.cpp` | `LiftGammaGain` | Lift、Gamma、Gain。値の型は決めたこと 5 |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ShadowsMidtonesHighlights.h/.cpp` | `ShadowsMidtonesHighlights` | 各色 ＋ 範囲。各色の値の型は決めたこと 5 |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/SplitToning.h/.cpp` | `SplitToning` | Shadows、Highlights、Balance |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ColorCurves.h/.cpp` | `ColorCurves` | Master / Red / Green / Blue / Hue vs Hue / Hue vs Sat / Sat vs Sat / Lum vs Sat の 8 本の Curve パラメータ。既定のカーブは URP と同じ（キーの無いカーブの扱いは決めたこと 4）。Hue vs Hue、Hue vs Sat は前後の繰り返しを Loop にする（FR-INS-10 の決めたこと） |
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ColorLookup.h/.cpp` | `ColorLookup` | Lookup Texture（URP と同じ、横に並べた 2D のストリップ。読める大きさも URP のドキュメントに合わせる）、Contribution。`IsActive()` は URP と同じ（テクスチャがあり、大きさが正しく、Contribution > 0） |
| RenderPipeline | `RenderPipeline/Volume/AnimationCurve.h/.cpp` | `SDEngine::RenderPipeline::AnimationCurve`、`Keyframe`、`CurveWrapMode`、`Evaluate(float time) const` | Curve パラメータ（D-VOL-02）の値と評価。キーは Unity の Keyframe と同じ `time`、`value`、`inTangent`、`outTangent`、前後の繰り返しは `preWrapMode`、`postWrapMode`（ファイルでは `m_Curve` の `inSlope`、`outSlope` と `m_PreInfinity`、`m_PostInfinity`。D-ENG-62 (8)。weighted は持たない）。キーの間は Unity と同じエルミート補間。Volume のパラメータと同じ RenderPipeline に置く（D-ENG-52 の (2)）。評価はヒープを確保しない |
| RenderPipeline | `RenderPipeline/PostProcess/CurveTexture.h/.cpp` | `SDEngine::RenderPipeline::CurveTexture` | Color Curves の 8 本を、LUT ビルダーが読める 1 次元のテクスチャ（URP と同じ 128 の幅。8 本を 8 行に並べた 2D）に CPU で焼いて上げる。`ColorGradingLut`（FR-PP-01）と同じく、VolumeStack のハッシュが変わったときだけ作り直す（D-PP-02） |
| RenderPipeline | `RenderPipeline/PostProcess/ColorGradingParameters.h/.cpp`（足す） | — | 5 つの効果（Color Lookup を除く）の定数を足す。CPU 参照実装も同じ構造体を受ける |
| RenderPipeline | `RenderPipeline/PostProcess/ColorGradingLut.cpp`、`UberPass.cpp`（変える） | — | 5 つの効果を LUT ビルダーに足す（§3.1 で確かめた URP の順）。Color Lookup は、§3.1 で確かめた URP の位置（HDR の Grading では Uber の LUT の適用のあと）で当てる |
| RenderPipeline | `RenderPipeline/PostProcess/LookupTextures.h/.cpp` | `LookupTextures` | Color Lookup の Texture パラメータ（GUID）から、読み込んだ 2D のストリップの GPU のテクスチャを引く（`MaterialCache` と同じ形。読み込みは Asset。D-ENG-53 (2)）。大きさが URP の読める大きさでないときは `LogWarning` を 1 回出し、`IsActive()` を false にする |
| シェーダ | `Runtime/Shaders/PostProcess/ColorGradingLut.hlsl`、`Uber.hlsl`（変える）、`ColorGrading.hlsli` | — | 各効果の式（URP と同じ式。出典をコメントに書く）。`ColorGrading.hlsli` は LUT ビルダーと Uber の両方が使う式 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.h/.cpp`（足す） | `ApplyColorLookupReference()` ほか | CPU 参照実装に 6 つの効果を足す。Color Curves は `AnimationCurve::Evaluate` で求めた値を、GPU と同じ 128 の幅で引く |
| テスト | `Tests/Runtime.Tests/RenderPipeline/ColorGradingEffectsTests.cpp` | — | 受け入れ条件 1 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/AnimationCurveTests.cpp` | — | カーブの評価 |
| テストデータ | `Tests/Data/PostProcess/lut_identity_32.png`、`lut_warm_32.png` と `.meta` | — | Color Lookup のテスト用の 2D のストリップ（1024×32）。`Tools/` のスクリプトで作って Git に入れる（Unity の資材は使わない。NFR-08） |
| テストシーン | `Tests/Scenes/test_pp_channel_mixer.scene` ほか 6 つと、それぞれの `.volumeprofile` | — | FR-PP-01 の共通のシーンの Profile を替えたもの（[40_検証](../../仕様書/品質/40_検証.md) §3.8 の `test_pp_<effect>`）。合否の条件ではないが、ほかの効果と同じく候補を作る |
| Core ほか（Volume のパラメータ型） | `VolumeParameter<Vector4>` | — | Vector4 の型を足す。型情報の ftype は `vec4`、YAML は `{x, y, z, w}`（D-VOL-15、D-ENG-61 (1)）。補間は成分ごとの lerp（D-VOL-13 と同じ） |
| RenderPipeline | `DummyOverrideA` か `DummyOverrideB`（FR-VOL-03） | — | Vector4 のパラメータを 1 つ足す（D-VOL-16） |
| テスト | `Tests/Runtime.Tests/RenderPipeline/DummyOverrideTests.cpp`（変える） | `DummyOverrideTests`（C++） | 「型をすべて使う」の期待を 10 型に広げる（D-VOL-16） |
| テスト | `Tests/Editor.Tests/Assets/VolumeProfileSerializerTests.cs`（変える） | `VolumeProfileSerializerTests`（C#） | 保存と読み込みの往復を 10 型に広げる（D-VOL-16） |

- 項目の全部、既定値、範囲は Unity URP 6.7 のドキュメントから一覧を作り、出典の URL をコードのコメントと報告に書く（§3.2 の注）。
- カーブを編集する画面は「Color Curves 用カーブエディタ」（FR-INS-10）で作る。この要件は、Profile のファイル（D-ENG-59 の YAML）に書いたカーブで確かめる。
- Curve のブレンドは t > 0 で置き換える（D-VOL-12）。URP の Color Curves のブレンド（焼いたカーブを補間する）との差を確かめて記録し、差を進める役に報告する（D-VOL-12 の「FR-PP-04 で Unity との差を見直す」）。

### 手順

1. URP 6.7 のドキュメントから 6 つのオーバーライドの項目の一覧を作る。URP の `LutBuilderHdr` と `UberPost` で各効果の式と、Color Lookup を当てる位置を確かめる。
2. `AnimationCurve` を作り、`AnimationCurveTests` を通す（下の 1）。テストを先に書く。`VolumeParameter` の Curve（FR-VOL-01）と `VolumeProfileLoader`（FR-VOL-02）の Curve の値をこの型にする。
3. 6 つのオーバーライドを作り、自己登録のマクロで登録する（カテゴリは Post-processing）。型情報と C# の生成物を作り直す。
4. CPU 参照実装に 5 つの効果を足し、`ColorGradingLut.hlsl` に同じ式を足す。`CurveTexture` を作る。`ColorGradingEffectsTests` の LUT の分を通す（下の 2）。
5. `LookupTextures` と Uber の Color Lookup を作り、テスト用の LUT を `Tools/` のスクリプトで作る。`ColorGradingEffectsTests` の Color Lookup の分を通す（下の 3）。
6. Curve のブレンドの URP との差を測って記録する（下の動作検証の表）。
7. テストシーンと Profile を作り、`--compare` で候補を作る。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/AnimationCurveTests.cpp
TEST_CASE("AnimationCurve evaluates keys, Hermite segments and wrap modes like Unity")
{
    const AnimationCurve curve({{0.0f, 0.0f, 0.0f, 2.0f}, {1.0f, 1.0f, 0.0f, 0.0f}}, CurveWrapMode::Loop, CurveWrapMode::Loop);
    CHECK(curve.Evaluate(0.0f) == doctest::Approx(0.0f));
    CHECK(curve.Evaluate(1.0f) == doctest::Approx(1.0f));
    CHECK(curve.Evaluate(0.5f) == doctest::Approx(HermiteReference(0.0f, 0.0f, 2.0f, 1.0f, 1.0f, 0.0f, 0.5f)));
    CHECK(curve.Evaluate(1.25f) == doctest::Approx(curve.Evaluate(0.25f)));   // Loop
}

// Tests/Runtime.Tests/RenderPipeline/ColorGradingEffectsTests.cpp（受け入れ条件 1）
TEST_CASE("each color grading effect bakes the same LUT as the CPU reference within 2/255")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    for (const ColorGradingParameters& parameters : MakeColorGradingEffectCases())
    {
        // 効果ごとに既定値と端の値。Color Curves は Master の S 字、Hue vs Hue の端をまたぐキー、Lum vs Sat の段
        const auto gpu_lut = BakeColorGradingLutAndReadBack(gpu, parameters);
        const auto cpu_lut = BuildColorGradingLutReference(parameters, 32);
        const float max_error = MaxChannelDifference(gpu_lut, cpu_lut);
        LogInfo("color grading {}: max error {}", parameters.name, max_error);
        CHECK(max_error <= GetTolerance("color_grading_lut"));  // 2/255
    }
}

TEST_CASE("color lookup applied in the uber pass matches the CPU reference within 2/255")
{
    // §3.1 の位置（LUT の外）で当てるので、色の段階の入力を Uber に通して読み戻し、
    // 内部の LUT の CPU 参照実装 → ApplyColorLookupReference（lut_warm_32、Contribution 0.5）と比べる
}
```

- `MakeColorGradingEffectCases` と `BakeColorGradingLutAndReadBack` は FR-PP-01 の `ColorGradingLutTests` の関数を `Tests/Runtime.Tests/RenderPipeline/ColorGradingTestUtilities.h` に移して使い回す。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. LUT が CPU 参照実装と ≤ 2/255 | `ColorGradingEffectsTests`（doctest の GPU のテスト。D-TST-11）: 効果ごとに値を変えて LUT を焼いて読み戻し、CPU 参照実装と各チャンネルを比べる。Color Lookup は §3.1 で確かめた URP の順序に従い、内部の LUT に入らないなら、Uber の出力を読み戻して CPU 参照実装と ≤ 2/255 で比べる | `Build/test-log.txt` の効果ごとの最大誤差と doctest の結果 |
| （関連）カーブの評価 | `AnimationCurveTests`: キーの上、キーの間、前後の繰り返しの値を、Unity の AnimationCurve と同じ式で求めた値と比べる | 同上 |
| （D-VOL-12）Curve のブレンド | Curve のブレンドは t > 0 で置き換える形（D-VOL-12）。2 つの Profile を t = 0.5 でブレンドしたときの Color Curves の LUT と、URP の形（焼いたカーブを t で補間）で CPU で求めた LUT の差を測って記録し、差を報告する | `Build/test-log.txt` の記録 |
| （関連）画像の候補 | ヘッドレス実行（FR-TST-01）で 6 つの `test_pp_<effect>` を描き、`--compare` で候補と比べる（D-TST-04 の画像テストの行） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `Tests\RunTests.bat Debug` と `Release` | `Build/test-results.txt` |

### 先に要るもの

- PP パイプラインの骨格と基本トーンマップ（FR-PP-01。LUT ビルダーと §3.1 の順序の確認）
- 無効な効果のパス省略（FR-VOL-04）、Volume のコア（FR-VOL-01。Curve と Texture のパラメータ型）、Volume Profile の保存と読み込み（FR-VOL-02。Curve の YAML）
- GUID と .meta（FR-PRJ-05）、glTF・テクスチャのインポータ（FR-PRJ-06。Lookup Texture の読み込み）

### 実装で確かめること

- Unity の `m_PreInfinity`、`m_PostInfinity` の整数と、WrapMode（Clamp、Loop、PingPong）の対応。Unity が書いたファイルで確かめ、FR-VOL-02 の `VolumeProfileSerializer`（C#）と `VolumeProfileLoader`（C++）が同じ整数を使っていることを確かめる。
- URP の Color Curves が、Hue vs Hue などのキーの無いカーブで返す値（URP の `TextureCurve` の `zeroValue`）。決めたこと 4 に合わせて参照実装を書く。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Color Lookup の判定: §3.1 で確かめた URP の順序に従う。内部の LUT に入らないなら、Uber の出力を読み戻して CPU 参照実装と ≤ 2/255 で比べる。
2. Lookup Texture の形式は URP と同じ（横に並べた 2D のストリップ）。読める大きさも URP のドキュメントに合わせる。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: URP と同じく、Lookup Texture のインポートの設定（sRGB を切る、mip を作らない、圧縮しない）が違うときは、Console に警告を 1 回出して `ColorLookup::IsActive()` を false にする（値は直さない）。テスト用の LUT の `.meta` は、その設定で置く。判定はテクスチャのインポータ（FR-PRJ-06）の設定を読む 1 つの関数 `IsValidLookupTexture()` に置く。理由: URP と同じ見え方になり、条件を足すときも関数 1 つで済む。
4. 自己解決（D-PH-31）: `AnimationCurve` は Unity と同じくキーが無いと 0 を返す。`ColorCurves` の側で、キーの無い Hue vs Hue、Hue vs Sat、Sat vs Sat、Lum vs Sat の 4 本は中立の値 0.5 として焼く（URP の `TextureCurve` の `zeroValue` と同じ。カーブごとの中立の値は `ColorCurves` の表の 1 か所に置く）。Profile のファイルの形は変えない。理由: ファイルの形を Unity と同じに保ったまま、URP と同じ結果になる。
5. 自己解決（D-PH-31）: Vector2 を足した D-VOL-12 と同じ形で、Volume のパラメータ型に Vector4 を足す（補間は成分ごとの lerp。D-VOL-13 と同じ。ファイルは D-ENG-61 (1) の `{x: , y: , z: , w: }`）。Lift Gamma Gain と Shadows Midtones Highlights の各色は URP と同じ Vector4（xyz が色、w が全体の明るさのずれ）にする。作るときに、[13_Volume](../../仕様書/描画/13_Volume.md) のパラメータ型と D-VOL-15 に従い、テスト用ダミーオーバーライド（FR-VOL-03）に Vector4 のパラメータを 1 つ足し、`DummyOverrideTests` の期待を 10 型に広げて「型をすべて使う」を確かめる（D-VOL-16）。理由: Unity のファイルの値をそのまま写せ、型を足す手順は Vector2 と同じで済む。
