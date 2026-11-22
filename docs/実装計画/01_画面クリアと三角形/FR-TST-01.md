# FR-TST-01 ヘッドレス実行と画像比較 CLI

| 項目 | 内容 |
|---|---|
| まとまり | [01 画面クリアと三角形](../01_画面クリアと三角形.md) |
| 仕様書 | [40_検証](../../仕様書/品質/40_検証.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[40_検証](../../仕様書/品質/40_検証.md) §2、§3.1〜§3.5、§3.7、§3.8）、[development-rules](../../development-rules.md) §2.1、決定記録（D-TST-08）、[batch-files](../../rules/batch-files.md)、規約から作った。これができると、`RunTests.bat` の L2 が SKIP でなくなり、このまとまりの画像テスト（FR-RHI-04、FR-RHI-06、FR-RG-01、FR-RG-04、FR-PRJ-06）を判定できる。

### 受け入れ条件（仕様書のまま）

1. 三角形の描画（FR-RHI-02）を CLI 1 回で合否判定できる。

要件の中身: ヘッドレス実行（`Runtime.exe --scene --frames --capture`。エディタ無しで動く）、画像比較の CLI（平均絶対誤差・最大誤差、任意で NVIDIA FLIP）、`Tests/RunTests.bat` が L0〜L2 をまとめて実行して 1 つのテキストに結果を出す。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp` | `SDEngine::CommandLineOptions`、`ParseCommandLine()` | `--scene <名前>`、`--frames N`（今ある）、`--capture <PNG のパス>`、`--debug-layer`（今ある）、`--gpu-validation`。知らない引数や数でない N は `Result` の失敗で返し、`main` が理由をログに書いて終了コード 2 で終える |
| Runtime.exe | `main.cpp`（変える） | — | `--scene` を受けたら、テストシーンを N フレーム描き、最後のフレームを読み戻して `--capture` の PNG に書く。窓を作るかは「確認したいこと」の 3 |
| Runtime.exe | `Runtime/Runtime/TestScenes.h/.cpp` | `FindTestScene(std::string_view name)` | テストシーンの名前（`test_triangle`、`test_textured_quad`、`test_sponza`、`test_render_graph`。D-TST-05）から描く関数を引く。シーンの持ち方は「確認したいこと」の 2 |
| Core | `Core/ImageCompare.h/.cpp` | `SDEngine::CompareImages(std::span<const uint8_t> a, std::span<const uint8_t> b, ...)` | 同じ大きさの 2 枚の RGBA8 の画像から、平均絶対誤差と最大誤差（0〜1 の値）を返す。GPU を使わない |
| Asset | `Asset/ImageFile.h/.cpp` | `SaveImagePng()`、`LoadImagePng()` | DirectXTex（WIC）で PNG を書き、読む。読み込みは FR-RHI-04 のテクスチャの読み込みと揃える |
| Asset | `Asset/ImageManifest.h/.cpp` | `SDEngine::Asset::ImageManifest` | `Tests/Images/manifest.json`（nlohmann/json）。画像ごとの承認の状態（`approved`）、作ったときの GPU 名とドライバの版（[40_検証](../../仕様書/品質/40_検証.md) §3.4） |
| RHI | `RHI/Device.h/.cpp`（足す） | `GetAdapterName()`、`GetDriverVersion()` | マニフェストに書く GPU 名とドライバの版。GPU かドライバが違えば「GOLDEN-STALE」と出すため |
| 画像比較の CLI | 置き場所は「確認したいこと」の 4 | — | 2 枚の PNG（または 1 枚とマニフェストの候補）を比べ、2 つの誤差を出し、画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）で合否を終了コードにする。FLIP は任意なので、今は作らない |
| テスト | `Tests/RunTests.bat`（変える） | L2 の行 | マニフェストの画像ごとに、ヘッドレス実行で描いて比べ、PASS / FAIL / GOLDEN-STALE を出す。承認待ちの数を出す（FAIL にしない）。候補が無いときは、描いた画像を候補として保存し、承認待ちに数える。ASCII だけで書く（[batch-files](../../rules/batch-files.md)） |

- 候補と golden は、マニフェストの `approved` で区別する（FR-TST-04。[40_検証](../../仕様書/品質/40_検証.md) §2）。承認は、すべて作り終えたあとにまとめて利用者が行う（D-PH-09）。
- SKIP は PASS に数えず、理由付きで別に数える（[40_検証](../../仕様書/品質/40_検証.md) §3.5）。
- 描画が変わる要件の L2 では GPU-Based Validation を有効にする（[40_検証](../../仕様書/品質/40_検証.md) §3.1。`--gpu-validation`）。

### 手順

1. `CompareImages` のテスト（下の 1、GPU を使わない）を書いて失敗を確かめてから作る。
2. `ImageFile` と `ImageManifest` を作る。PNG の書き込みと読み込みの往復、マニフェストの読み書きをテストで確かめる（下の 2）。
3. `CommandLine` と `TestScenes` を作り、`Runtime.exe --scene test_triangle --frames 1 --capture <パス>` で PNG が書かれることを確かめる。
4. 画像比較の CLI を作り、三角形を CLI 1 回で合否判定する（受け入れ条件 1）。わざと違う画像（1 画素だけ大きく変えた PNG）で FAIL になることも確かめる。
5. `RunTests.bat` の L2 を作る。L2 の行の「not implemented yet」を消す。
6. このまとまりで「実装済み・未検証」にした画像テスト（FR-RHI-04、FR-RHI-06、FR-RG-01、FR-RG-04、FR-PRJ-06）の候補を保存し、検証をまとめて行う（[development-rules](../../development-rules.md) §2.1）。
7. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Core/`、`Tests/Runtime.Tests/Asset/`）

```cpp
// Core/ImageCompareTests.cpp（GPU を使わない）
TEST_CASE("identical images have zero error")
{
    const std::vector<uint8_t> image(16 * 16 * 4, 128);
    const auto result = SDEngine::CompareImages(image, image, 16, 16);
    CHECK(result.mean_absolute_error == 0.0);
    CHECK(result.max_error == 0.0);
}

TEST_CASE("one pixel off by 10 gives max error 10/255 and a small mean error")
{
    std::vector<uint8_t> a(16 * 16 * 4, 128);
    std::vector<uint8_t> b = a;
    b[0] = 138;
    const auto result = SDEngine::CompareImages(a, b, 16, 16);
    CHECK(result.max_error == doctest::Approx(10.0 / 255.0));
    CHECK(result.mean_absolute_error == doctest::Approx(10.0 / 255.0 / (16 * 16 * 4)));
}

// Asset/ImageFileTests.cpp
TEST_CASE("a PNG written and read back has the same pixels")
{
    // 既知の模様を SaveImagePng で一時フォルダに書き、LoadImagePng で読んで完全一致する
}

TEST_CASE("the manifest keeps approved, GPU name and driver version for each image")
{
    // ImageManifest に 1 行足して書き、読み直して同じ値になる
}
```

- 平均絶対誤差を、全チャンネルの平均にするか、画素ごとの最大の平均にするかは、実装で確かめること（下）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 三角形を CLI 1 回で合否判定できる | 手順 4 の CLI を 1 回実行し、終了コードと 2 つの誤差を見る。わざと違う画像で FAIL になる | CLI の出力と終了コード（`Build/test-log.txt`） |
| `RunTests.bat` が L0〜L2 を 1 つのテキストに出す | `Tests\RunTests.bat` を Debug と Release で実行する | `Build/test-results.txt` の L2 の行（SKIP でない）、承認待ちの数の行 |
| 誤差の計算 | `ImageCompareTests` | doctest の結果 |
| PNG とマニフェスト | `ImageFileTests` | doctest の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- 平均絶対誤差の定義（全画素の全チャンネルの差の平均）。D-TST-04 の値（≤ 1/255）が、この定義で意味を持つか。
- ドライバの版を `IDXGIAdapter::CheckInterfaceSupport` で取れるか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **このまとまりの中の順番。** FR-TST-01 は表の最後だが、FR-RHI-04、FR-RHI-06、FR-RG-01、FR-RG-04、FR-PRJ-06 の受け入れ条件が画像テスト（候補との比較）で、それまでは「実装済み・未検証」のまま進むことになる（[development-rules](../../development-rules.md) §2.1）（おすすめ: FR-TST-01 を FR-TST-02 のすぐあと（このまとまりの 2 番目）に移す。三角形（FR-RHI-02）は「画面クリアと三角形」でできているので、先に作れる。まとまりのファイルの表を直す）。
2. **`--scene` のシーンの持ち方。** Scene の JSON（FR-EDT-09）と ECS はまだ無い（おすすめ: Runtime.exe の中に、テストシーンの名前と描く関数の表を C++ で持つ。Scene の JSON ができたら、JSON のシーンに置き換える）。
3. **ヘッドレス実行で窓を作るか。**（おすすめ: `--scene` を受けたら窓もスワップチェーンも作らず、描画先のテクスチャに描いて読み戻す。D-TST-08 のテストと同じ形で、無人の実行でも止まらないため）。
4. **画像比較の CLI の置き場所。** [project-structure](../../project-structure.md) に、別の exe の置き場所が無い（おすすめ: Runtime.exe のオプション（`--compare <候補の名前>`）にし、描く、読み戻す、比べるを 1 回の実行で行う。受け入れ条件の「CLI 1 回」をそのまま満たし、プロジェクトが増えない）。
5. **候補の画像の置き場所と、FR-RHI-02 の受け入れ条件 4（候補の保存）。** マニフェストは `Tests/Images/manifest.json` と決まっているが、画像の置き場所は決まっていない。FR-RHI-02 の「確認したいこと」の 1 も、ここと一緒に決まる（おすすめ: 画像は `Tests/Images/<シーン名>.png` に置いて Git に入れる。FR-RHI-02 の候補は、この要件で保存する）。
6. **許容値の持ち方。** 許容値を `Tests/tolerances.json` に集めるのは FR-TST-05（「全体を通して守るもの」）（おすすめ: このとき `Tests/tolerances.json` を作り、画像テストの行の 2 つの値を置いて CLI が読む。ハッシュの確かめ（FR-TST-05）は FR-TST-05 で足す）。
