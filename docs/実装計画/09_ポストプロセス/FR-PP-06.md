# FR-PP-06 スクリーンスペース・レンズフレア

| 項目 | 内容 |
|---|---|
| まとまり | [09 ポストプロセス](../09_ポストプロセス.md) |
| 仕様書 | [14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[14_ポストプロセス](../../仕様書/描画/14_ポストプロセス.md) §2、§3.1 の D-PP-01 の順、§3.2 の表と注、D-PP-05、D-PP-07）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表（画素位置の計算）と §3.8 の `test_pp_<effect>`、決定記録（D-ENG-52、D-TST-09、D-TST-11、D-TST-12）、[coding-style](../../rules/coding-style.md) から作った。名前は 09 の作業の計画（`PostProcessPass`、`Overrides/`、`BloomPass` の `AddBloomPasses`、`UberPass`、`test_pp_<effect>` の共通のシーン）に合わせた。CPU と HLSL の共通ヘッダは、この要件で初めて置く（あとの FR-PP-05 の `PaniniProjection.h` も同じ置き方にする）。2026-11-25 に、まとまり 10 から 09 の FR-PP-02 のあとへ移した（D-PH-56。`UberPass` と `Uber.hlsl` を変える要件を 1 つのブランチで続けて作るため）。

### 受け入れ条件（仕様書のまま）

1. 確定: 画像テスト。

要件: Screen Space Lens Flare。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h/.cpp` | `SDEngine::RenderPipeline::ScreenSpaceLensFlare` | Intensity、Tint、Bloom Mip、First / Secondary / Warped Flare の倍率、Streaks（Multiplier、Length、Orientation、Threshold）ほか。全項目、既定値、範囲は URP 6.7 のドキュメントから一覧を作り、出典の URL を付ける（§3.2 の注）。`IsActive()` は Intensity > 0（URP と同じ条件にする） |
| RenderPipeline | `RenderPipeline/PostProcess/ScreenSpaceLensFlarePass.h/.cpp` | `AddScreenSpaceLensFlarePass` | Bloom の縮小の段（Bloom Mip で選ぶ段。FR-PP-02 の `AddBloomPasses` が作るもの）から明るい所を取り出し、画面の中心について反転・拡大したフレアの像と、Streaks（横に伸ばすぼかし）を作る。D-PP-01 の順で Bloom のあと、Uber の前。Bloom が無効（Intensity 0）のときは URP と同じ扱いにする（URP のソースで、Bloom が無効のときに縮小の段を作るかを確かめて合わせる。決めたこと） |
| RenderPipeline | `Runtime/Shaders/PostProcess/ScreenSpaceLensFlare.h` | `LensFlareGhostPosition(Float2 light_uv, float scale)` | フレアの像の位置の式。CPU と HLSL で同じ形の共通ヘッダ（`Runtime/Shaders/PostProcess/` に置く。あとの FR-PP-05 の `PaniniProjection.h` も同じ置き方）。テストの期待に使う |
| RenderPipeline（足す） | `RenderPipeline/PostProcess/UberPass.h/.cpp`、`Runtime/Shaders/PostProcess/Uber.hlsl` | — | フレアの出力を合成する。合成の位置は URP の Uber に合わせる（Bloom の合成と同じ所で足す。「実装で確かめること」） |
| RenderPipeline（足す） | `RenderPipeline/PostProcess/PostProcessPass.cpp` | — | Screen Space Lens Flare のスタブ（FR-PP-01）を、上のパスの呼び出しに替える。`VolumeStack::IsActive<ScreenSpaceLensFlare>()` が false なら足さない（FR-VOL-04） |
| シェーダ | `Runtime/Shaders/PostProcess/ScreenSpaceLensFlare.hlsl` | `CSMain` | フレアと Streaks の式 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/ScreenSpaceLensFlareTests.cpp` | — | 光源の位置から決まるフレアの位置を CPU の式と比べて測る（記録だけ。D-PP-07）。Bloom が無効のときの扱いが URP と同じこと。`IsActive()` が false のときにパスが無いこと |
| テストシーン | `Tests/Scenes/test_pp_screen_space_lens_flare.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。FR-PP-01 で決めた共通のシーンの Profile を替え（Bloom と Screen Space Lens Flare を有効）、画面の中に明るい光源（Emission の強い小さな球。画面の中心から外した位置）を入れる |

- Volume のオーバーライドの置き場所は D-ENG-52 の (2)、シェーダの置き場所は D-ENG-52 の (5)。
- 毎フレームのヒープ確保をしない（NFR-11）。

### 手順

1. URP 6.7 のドキュメントから項目、既定値、範囲の一覧を作り、出典の URL をコードのコメントに書く。オーバーライドを作り、自己登録する（カテゴリは URP と同じ Post-processing）。
2. URP のソースで、Bloom が無効のときに Screen Space Lens Flare が縮小の段を作るか（作らずにフレアも出さないか）を確かめ、確かめた版とファイルをコメントに書く。テストの期待をその扱いで書く（下の 2）。
3. `ScreenSpaceLensFlare.h` と `ScreenSpaceLensFlareTests` のフレアの位置の測定を書く（下の 1）。
4. `ScreenSpaceLensFlarePass` と `ScreenSpaceLensFlare.hlsl` を作り、Uber に合成を足す。
5. `PostProcessPass` のスタブを替える。前のテストシーンの候補が変わらないことを確かめる（D-TST-12 の (1)。前のシーンの Profile に Screen Space Lens Flare が無い）。
6. `test_pp_screen_space_lens_flare.scene` を作って Git に入れ、ヘッドレス実行で候補を作る（承認待ち）。
7. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード

```cpp
// Tests/Runtime.Tests/RenderPipeline/ScreenSpaceLensFlareTests.cpp
// 40_検証 の画素位置の計算（記録だけ。D-PP-07）
TEST_CASE("lens flare ghosts appear where the CPU formula places them")
{
    GpuTestContext gpu({.enable_gpu_based_validation = true});
    // 黒い画面の既知の位置に明るい点を 1 つ置いた入力で Bloom と Lens Flare を描き、フレアの像（First と Secondary）の明るさの重心を求め、
    // LensFlareGhostPosition() で求めた位置との差（画素）をログに書く。合否には使わない
    const std::vector<float> errors = MeasureLensFlareGhostErrors(gpu, LIGHT_UV);
    for (const auto& [index, error] : std::views::enumerate(errors))
    {
        LogInfo("lens flare ghost {}: {:.3f} px", index, error);
    }
    CHECK(gpu.GetDebugMessageCount() == 0);
}

TEST_CASE("lens flare with bloom disabled behaves like URP")
{
    // Bloom の Intensity を 0、Lens Flare の Intensity を 1 にして描く。
    // 期待は手順 2 で確かめた URP の扱い（例: URP が縮小の段を作らずフレアも出さないなら、Lens Flare のパスが Render Graph に無く、出力が Bloom も Lens Flare も無いときと一致する）
}

TEST_CASE("lens flare pass is skipped when intensity is 0")
{
    // Intensity 0 の Profile で 1 フレームを組み立て、パスの名前が Render Graph の出力（FR-RG-06）に無い（FR-VOL-04 の形）
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | ヘッドレス実行（FR-TST-01）で `test_pp_screen_space_lens_flare` を描き、`--compare <候補>` で比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。GPU-Based Validation を有効にする | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| （40_検証 の暫定値の行）画素位置の計算（Lens Flare） | `ScreenSpaceLensFlareTests`: フレアの位置の誤差を測ってログに書く。合否には使わない（D-PP-07） | `Build/test-log.txt` の測定値 |
| （関連）Bloom が無効のとき | `ScreenSpaceLensFlareTests`: Bloom の Intensity を 0 にしたとき、確かめた URP の扱いのとおりになる | `Build/test-log.txt` の doctest の結果 |
| （関連）パスの省略 | `ScreenSpaceLensFlareTests`: Intensity 0 でパスが無い | 同上 |
| （関連）実行順 | 「Unity / URP と同じパラメータ名と実行順」（FR-PP-08）のテストで、位置が Bloom のあと | `Build/test-log.txt` |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: 前のシーンの Profile に Screen Space Lens Flare が無いので効かない。前のシーンが候補のまま PASS | `Build/test-results.txt` の L2 の行 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11） | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 先に要るもの

- Bloom・レンズ系の効果（FR-PP-02。Bloom の縮小の段）
- PP パイプラインの骨格と基本トーンマップ（FR-PP-01）、無効な効果のパス省略（FR-VOL-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- URP 6.7 の Screen Space Lens Flare の項目名と既定値（ドキュメントの URL と取得日をコメントに書く）。
- フレアの像の作り方（反転と拡大の倍率、Warped Flare の歪み、Streaks のぼかしの段の数）と、Uber で合成する位置を、URP の `ScreenSpaceLensFlare` のシェーダと `PostProcessPass` で確かめる。コードは写さず、確かめた版とファイルをコメントに書く。
- Bloom Mip が Bloom の段の数より大きいときの扱い（URP と同じに切り詰める）。

### 確認したいこと

無い（2026-11-23 の時点。決めたことのほかに、決まっていないことは見つからなかった）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 40_検証 の暫定値の行「画素位置の計算」の Lens Flare の分は、光源の位置から決まるフレアの位置を CPU の式と比べて測り、値を記録する。合否には使わない（D-PP-07）。
- Bloom が無効（Intensity 0）のときは URP と同じ扱いにする（URP のソースで、Bloom が無効のときに Lens Flare が縮小の段を作るかを確かめて合わせる）。
