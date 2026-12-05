# FR-VT-01 ビジュアルテストの仕組み

| 項目 | 内容 |
|---|---|
| まとまり | [18 ビジュアルテスト](../18_ビジュアルテスト.md) |
| 仕様書 | [44_ビジュアルテスト](../../仕様書/品質/44_ビジュアルテスト.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[44_ビジュアルテスト](../../仕様書/品質/44_ビジュアルテスト.md) §2、§3 の表の読み方、§4.1）、D-TST-27、D-TST-34、D-TST-35、D-PH-69 から作った。

### 受け入れ条件（仕様書のまま）

1 つの項目を足すと、その組が撮られ、VRT と応答の検査の結果が出る。わざとパラメータを効かなくすると、応答の検査が FAIL になる。reviews のページに、組が横に並び、結果が出る

### 今の形（2026-12-05 に調べた）

- `Runtime/Core/ImageCompare.h` の `CompareImages` が、RGBA8 の 2 枚の平均絶対誤差と最大誤差を出す。領域を指定して測る関数は無い。
- `Runtime/Runtime/ImageComparison.h` の `CompareWithCandidate` が、golden（`Tests/Images/<名前>.png`）と比べ、`Tests/Images/manifest.json` を読み書きする。許容値は `LoadImageTolerance` で `Tests/tolerances.json` から読む。
- `Runtime/Runtime/VariantComparison.h` の `RunVariantComparison` が、同じシーンを設定 A と B で描いて比べる（`--compare-variants`）。golden は使わない。
- 終了コードは `Runtime/Runtime/ExitCodes.h`（PASS=0、FAIL=1、BAD_ARGUMENTS=2、GOLDEN_STALE=4、MISSING_DATA=5）。
- `Tools/Test-Images.ps1`（ASCII だけ）は `Tests/Images/manifest.json` の画像だけを回し、`Build/image-results.txt` に PASS、FAIL、CHANGED、NEW、STALE、SKIP を書く。
- `docs/tools/Update-ImageReview.ps1` は `Tests/Images` の直下だけを集め、`docs/reviews/画像の承認.md` を作る。
- テストのシーンは `Tests/Scenes/` の直下にある。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Runtime/Core/ImageRegionStats.h`、`.cpp`（足す） | `ImageRect`、`RegionStats`、`MeasureRegion`、`ResponseExpectation`、`EvaluateResponse` | RGBA8 の矩形で、sRGB を線形に戻した Rec.709 の Y の平均、R・G・B の平均、Y の分散、勾配が閾値を超える画素数を測る。組の画像の値を並べ、期待の向き（A < B）を相対の閾値で判定する。純粋な関数で、GPU を使わない |
| Runtime | `Runtime/Runtime/VisualTest.h`、`.cpp`（足す） | `RunVisualItem` | `--visual-item <項目の JSON>` で動く。項目の JSON（シーンのファイル、Off・On・調整の上書き、測る領域、応答の期待）を読み、組の画像を撮る。画像ごとに `Tests/Images/Visual/<機能>/<項目>/` の golden と VRT をし、組で応答の検査をして、結果を JSON（`Build/visual/<機能>/<項目>.json`）に書く。終了コードは `ExitCodes.h` を使う |
| Runtime | `Runtime/Runtime/CommandLine.cpp`（変える） | `ParseCommandLine` | `--visual-item` を足す |
| Tools | `Tools/Test-Images.ps1`（変える。ASCII だけ） | — | `Tests/Images/Visual/manifest.json` の項目も回し、結果の行に VRT の判定と応答の検査の判定を出す。応答の検査の FAIL も FAIL に数える |
| Tests | `Tests/tolerances.json`（変える） | — | 応答の検査の閾値（既定は相対 5%） |
| docs/tools | `docs/tools/Update-VisualReview.ps1`（足す） | — | `Tests/Images/Visual` と `Build/visual` の結果を集め、`docs/reviews/visual/` と `docs/reviews/ビジュアルテストの承認.md` を作る。機能、項目の順に見出しを作り、組の画像を横に並べ、VRT と応答の検査の結果を出す。応答の検査が FAIL の組に、承認できない印を出す |
| Tests | `Tests/Runtime.Tests/Core/ImageRegionStatsTests.cpp`（足す） | — | 測る値と応答の判定の単体テスト |
| Tests | `Tests/Scenes/visual/sample/`（足す） | — | 仕組みを確かめる見本の項目。効くパラメータの項目と、わざと効かないパラメータの項目を 1 つずつ置く |

### 手順

1. `ImageRegionStatsTests.cpp` を先に書く（下のテストコード）。
2. `ImageRegionStats` を足す。
3. 項目の JSON の形を決め、`VisualTest` と `--visual-item` を足す。golden の読み書きと承認は、今の `CompareWithCandidate` と同じ流れにし、置き場所と manifest だけを変える。
4. 見本の項目を `Tests/Scenes/visual/sample/` に置く。
5. `Test-Images.ps1` に Visual の項目を足す。
6. `Update-VisualReview.ps1` を足し、`docs/rules/wiki.md` に 1 行足す。

### テストコード

```cpp
TEST_SUITE("ImageRegionStats")
{
    TEST_CASE("一様な灰色の領域の Y の平均は線形の値になる")
    {
        // sRGB の 128 は線形でおよそ 0.2159
        const auto image = MakeSolidRgba8(8, 8, 128, 128, 128);
        const auto stats = sdengine::MeasureRegion(image, 8, 8, {0, 0, 8, 8});
        CHECK(stats.luminance_mean == doctest::Approx(0.2159).epsilon(0.01));
        CHECK(stats.luminance_variance == doctest::Approx(0.0));
    }

    TEST_CASE("期待の向きと逆なら FAIL")
    {
        const sdengine::ResponseExpectation expectation{.relative_threshold = 0.05f};
        CHECK(sdengine::EvaluateResponse(0.2f, 0.3f, expectation).passed);
        CHECK_FALSE(sdengine::EvaluateResponse(0.2f, 0.205f, expectation).passed);
        CHECK_FALSE(sdengine::EvaluateResponse(0.3f, 0.2f, expectation).passed);
    }
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1 つの項目を足すと、組が撮られ、VRT と応答の検査の結果が出る | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Runtime` のあと、`Build\tests\Debug\Runtime.Tests.exe -ts="ImageRegionStats"` と `pwsh -NoProfile -File Tools/Test-Images.ps1 -Filter "sample/"` | テストの結果の行、`Build/image-results.txt` の見本の行（VRT と応答の判定）、`Tests/Images/Visual/sample/<項目>/` の `off.png`、`on.png`、`adjust.png` |
| わざとパラメータを効かなくすると、応答の検査が FAIL | 同じ `Test-Images.ps1 -Filter "sample/"` で、効かないパラメータの項目の行を見る | `Build/image-results.txt` のその行が応答の検査の FAIL |
| reviews のページに、組が横に並び、結果が出る | `pwsh -NoProfile -File docs/tools/Update-VisualReview.ps1` のあと、`docs/reviews/ビジュアルテストの承認.md` の見本の項目の節を読む | ページの節に 3 枚の画像の埋め込みが 1 行に並び、VRT と応答の判定の文がある。FAIL の項目に承認できない印がある |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 撮る組で、効かないパラメータの項目を Test-Images.ps1 の全体の FAIL に数えるか。見本の効かない項目は、FAIL になることを確かめる専用なので、全体の実行（絞り込みなし）では回さない印を項目の JSON に持たせる。
- Obsidian で画像を横に並べる書き方（表の中に `![[...]]` を置くか、幅を指定して 1 行に置くか）を、実際のページで確かめる。

### 先に要るもの

- Deferred 描画の骨格（FR-RND-01）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）

### 確認したいこと

- 応答の検査の閾値は、相対 5% の暫定値で始める（D-TST-35）。見本の項目で測った値を見て、変えるかを決める。
