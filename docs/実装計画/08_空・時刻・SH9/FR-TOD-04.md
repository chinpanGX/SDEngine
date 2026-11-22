# FR-TOD-04 空気遠近

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、[40_検証](../../仕様書/品質/40_検証.md) の許容値の表（空気遠近の行）と §3.8、[12_描画](../../仕様書/描画/12_描画.md)（D-RND-06、パス表）、決定記録（D-TOD-04、D-TOD-05、D-TOD-06、D-TST-11、D-TST-12、D-ENG-59）、[coding-style](../../rules/coding-style.md) から作った。名前は、このまとまりの「大気散乱の空と環境光」（FR-RND-05）と、03 の Volume（`VolumeComponent`、`VolumeParameter`）、06 の透明パス（FR-RND-03）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 画像テスト（D-TST-04 の画像テスト行）。
2. 40_検証 の「空気遠近（CPU の式との一致）≤ 2/255」（D-TOD-04 で受け入れ条件に入れた）。

### 作るファイルとクラス

方式は Hillaire 2020 のカメラ空間の Aerial Perspective（3D の LUT、32³）を 4 つ目の LUT として足し、不透明と透明に掛ける（D-TOD-04）。切り替えは、Volume のオーバーライド「Aerial Perspective」（カテゴリは Sky）に持たせた Enabled で行う（D-TOD-05、D-TOD-06）。Enabled が切れているとき、または Profile にこのオーバーライドが無いときは、2 つのパスを RenderGraph に足さない。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/AerialPerspective.h/.cpp` | `SDEngine::RenderPipeline::AerialPerspective` | Volume のオーバーライド「Aerial Perspective」（`VolumeComponent` の派生。自己登録のマクロで、カテゴリは Sky。D-VOL-10）。`enabled`（`VolumeParameter<bool>`）を持つ（D-TOD-05、D-TOD-06）。`enabled` の既定値と、ほかのパラメータは「確認したいこと」の 3 |
| RenderPipeline | `RenderPipeline/Sky/AerialPerspectivePasses.h/.cpp` | `AddAerialPerspectiveLutPass`、`AddAerialPerspectivePass` | `AddAerialPerspectiveLutPass` は、カメラの錐台を 32³ に分け、奥行きごとの散乱光（RGB）と透過率（A に平均の 1 値）を 3D の LUT（`R16G16B16A16_FLOAT`）に焼くコンピュートのパス。Transmittance と Multi-scattering の LUT（FR-RND-05）を使う。`AddAerialPerspectivePass` は、Deferred Lighting（パス 8）とトゥーン（パス 9、10）のあと、Sky（パス 11）の前に、不透明の Scene Color に `color × 透過率 + 散乱光` を掛ける（空の画素は飛ばす）。LUT の奥行きの範囲は「確認したいこと」の 4 |
| RenderPipeline（変更） | `RenderPipeline/DeferredRenderer.cpp` | — | VolumeStack の `AerialPerspective` の `enabled` が true のときだけ、2 つのパスを登録する |
| RenderPipeline（変更） | 透明パス（パス 13。FR-RND-03） | — | 透明物のシェーダで、同じ 3D LUT を画素の深度で引いて掛ける（Premultiplied Alpha なので、散乱光はアルファを掛けて足す）。LUT が無いときは掛けない形をシェーダの定数で切り替える |
| シェーダ | `Runtime/Shaders/Sky/`: `AerialPerspectiveLut.hlsl`、`AerialPerspective.hlsl`、`AerialPerspectiveCommon.hlsli` | `CSMain`、`ApplyAerialPerspective` | 大気散乱の式は `Sky/AtmosphereCommon.hlsli`（FR-RND-05）を使う。`ApplyAerialPerspective` は不透明のパスと透明のシェーダが共有する |
| シェーダ（テスト用） | `Runtime/Shaders/Sky/AerialPerspectiveReadback.hlsl` | `CSMain` | 与えた画面の位置と距離で LUT を引いて `ApplyAerialPerspective` を掛けた色をバッファに書く（FR-RND-02 の `ExposureReadback.hlsl` と同じ置き方） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AtmosphereReference.h/.cpp`（FR-RND-05。足す） | `IntegrateAerialPerspectiveReference` | カメラから距離 d までの散乱光と透過率を、LUT を使わず同じ式で double で積分する CPU 参照実装 |
| Tests | `Tests/Runtime.Tests/RenderPipeline/AerialPerspectiveTests.cpp` | — | 受け入れ条件 2（doctest の GPU のテスト。D-TST-11）と、Enabled が切れているときにパスが登録されないこと（CPU） |
| テストシーン | `Tests/Scenes/test_aerial_perspective.scene`（D-TST-09、D-ENG-59） | — | 受け入れ条件 1。遠くまで同じ箱を並べたシーン（40_検証 §3.8）。Global Volume の Profile に Physically Based Sky と Aerial Perspective（Enabled を入れる）と固定露出を持つ。細かい中身は「確認したいこと」の 1。候補画像は `Tests/Images/test_aerial_perspective.png` で、`manifest.json` に `approved: false` で載せる |

### 手順

0. 前の要件の形を確かめる: Transmittance と Multi-scattering の LUT のハンドルの受け取り方（FR-RND-05 の `AtmosphereLuts`）、透明パスのシェーダの定数の置き方（FR-RND-03）、`DeferredRenderer` のパスの並び（パス 8〜11）。
1. `IntegrateAerialPerspectiveReference` を作る。CPU だけで、距離 0 で散乱光 0・透過率 1 になることを確かめる。
2. `AerialPerspective` のオーバーライドと、Enabled で 2 つのパスを足すかを切り替える形を作る。テストを先に書く（下の 2）。
3. `AddAerialPerspectiveLutPass` と `AddAerialPerspectivePass` を作る。テストを先に書く（下の 1）。
4. 透明パスに `ApplyAerialPerspective` を足す。
5. `test_aerial_perspective` を作り、`Runtime.exe --scene test_aerial_perspective --frames N --capture` で候補画像を作って、`manifest.json` に `approved: false` で足す。40_検証 §3.8 の行と中身が合っていることを確かめる。
6. 前のテストシーン（D-TST-12 の (1)）の候補画像が変わらないことを、`RunTests.bat` の L2 で確かめる。

### テストコード（`Tests/Runtime.Tests/RenderPipeline/`）

```cpp
// AerialPerspectiveTests.cpp（受け入れ条件 2）
TEST_CASE("aerial perspective from the 3D LUT matches the CPU formula within 2/255")
{
    const AtmosphereParameters atmosphere = MakeAtmosphereParameters(PhysicallyBasedSky{});
    const std::vector<AerialPerspectiveCase> cases = MakeAerialPerspectiveCases();  // 距離と方向と太陽の向きの組
    const std::vector<SDEngine::Float3> actual = ...;  // AerialPerspectiveReadback.hlsl で求めて読み戻す
    REQUIRE(actual.size() == cases.size());
    double max_error = 0.0;
    for (const auto& [index, test_case] : std::views::enumerate(cases))
    {
        const auto expected = ApplyAerialPerspectiveReference(atmosphere, test_case);  // 比べる量は「確認したいこと」の 2
        max_error = std::max(max_error, MaxAbsDifference(actual[index], expected));
    }
    MESSAGE("aerial perspective max error ", max_error * 255.0, " / 255");
    CHECK(max_error <= 2.0 / 255.0);
}

// AerialPerspectiveTests.cpp（D-TOD-05、D-TOD-06）
TEST_CASE("aerial perspective passes are added only when the override is present and enabled")
{
    CHECK_FALSE(RegisteredPassNames(MakeStack({})).contains("AerialPerspective"));            // オーバーライドが無い
    CHECK_FALSE(RegisteredPassNames(MakeStack({AerialPerspectiveOverride(false)})).contains("AerialPerspective"));
    CHECK(RegisteredPassNames(MakeStack({AerialPerspectiveOverride(true)})).contains("AerialPerspective"));
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 許容値（2/255）は `Tests/tolerances.json`（FR-TST-01）の「空気遠近（CPU の式との一致）」の行から読む。
- パスの登録の確かめ方は、02 の RenderGraph のテスト（登録したパスの名前を数える）と同じ道具を使う。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 画像テスト | `RunTests.bat` の L2 で、ヘッドレス実行（FR-TST-01）が `test_aerial_perspective` を `--compare Tests/Images/test_aerial_perspective.png --debug-layer --gpu-validation` で描き、候補と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補 |
| 2. CPU の式との一致 ≤ 2/255 | `AerialPerspectiveTests`: 距離と方向を変えた数点で、GPU の結果を読み戻し、CPU で同じ式を解いた値と比べる。最大誤差をログに出す | `Build/test-log.txt` の doctest の結果と MESSAGE の行 |
| （関連）切り替え | `AerialPerspectiveTests` の登録のテスト（CPU） | `Build/test-log.txt` の doctest の結果 |
| （D-TST-12）前のテストシーンの候補画像 | 扱い (1)（切れる）: 前のテストシーン（`test_sky` の 3 つ、`test_time_of_day` の 4 つ、06 と 07 のテストシーン）では、Profile に Aerial Perspective のオーバーライドが無いので空気遠近は掛からず（D-TOD-06）、シーンを書き換えずに候補画像を変えない | `Build/test-results.txt` の L2 の行（前のシーンが候補のまま PASS） |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11）、自分のコードの警告 0 | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 遠くの箱がかすむことは、`test_aerial_perspective` の出力画像を証拠に残す（L3 の代わりにはしない）。

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）
- 太陽の向きへの空・影・環境光の追従（FR-TOD-03）
- クラスタードライトと透明パス（FR-RND-03。透明物に掛けるため）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- 3D LUT の奥行きの刻みと、太陽が地平線の下のときの値を、論文と UE の実装の説明で確かめる（刻みの分布は「確認したいこと」の 4 が決まってから入れる）。
- 透明物のシェーダが、Premultiplied Alpha のまま空気遠近を掛けられるか（散乱光にアルファを掛ける形）を、透明物を含むシーンの出力画像で確かめる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 方式: Hillaire 2020 の Aerial Perspective の 3D LUT（32³）を 4 つ目の LUT として足し、不透明と透明に掛ける（D-TOD-04。12_描画 に書いてある）。
- 40_検証 の「空気遠近（CPU の式との一致）≤ 2/255」は判定に入れる（D-TOD-04）。
- 切り替えは、Volume のオーバーライド「Aerial Perspective」（カテゴリは Sky）に持たせた Enabled で行い、前のテストシーンでは切る（D-TOD-05、D-TOD-06。D-TST-12 の (1)）。前のテストシーンの Profile にはこのオーバーライドが無いので、書き換えない。
- 画像テストのシーンは、遠くまで同じ箱を並べた `test_aerial_perspective` をテストシーンの一覧（FR-TST-04）に足す。中身は着手時に決め、40_検証 §3.8 に書く（仕様書の変更）。

### 確認したいこと

1. `test_aerial_perspective` の細かい中身（40_検証 §3.8 は「遠くまで同じ箱を並べたシーン」だけ）。案: `test_sky` と同じ地面に、1 m の箱をカメラから 10 m、100 m、1 km、5 km、10 km の距離に 1 つずつ並べ、大きさを距離に比例させて同じ見かけの大きさにする。太陽は仰角 30°（Directional Light の向きで直接与える。Time Of Day は置かない）、露出は `test_sky` と同じ。決めたら 40_検証 §3.8 に書く（仕様書の変更）。
2. 「≤ 2/255」で比べる量。案: 固定の入力色（灰色 0.5）に空気遠近を掛けた HDR の色に、固定露出の係数を掛け、0〜1 に切り詰めた値（トーンマップの前）を成分ごとに比べる。散乱光と透過率を別々に比べる案もある。
3. Aerial Perspective のオーバーライドの Enabled の既定値と、Enabled 以外のパラメータ（D-TOD-06 は「方式を作るときに足す」）。案: Enabled の既定は true（オーバーライドを Profile に足せば掛かり、外せば掛からない。HDRP の Fog の Enable と同じ考え方）。ほかのパラメータは足さない（大気の値は Physically Based Sky のものを使う）。距離の倍率（かすみの強さを絵作りで変える値）が要るかは、デモ v1 で見てから決める。
4. 3D LUT の奥行きの範囲と分布。案: Hillaire 2020 と同じく、カメラから 32 km までを 32 枚に均等に分け、範囲の外は最後の 1 枚の値を使う。
