# FR-TST-01 ヘッドレス実行と画像比較 CLI

| 項目 | 内容 |
|---|---|
| まとまり | [01 画面クリアと三角形](../01_画面クリアと三角形.md) |
| 仕様書 | [40_検証](../../仕様書/品質/40_検証.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[40_検証](../../仕様書/品質/40_検証.md) §2 と注、§3.1〜§3.5、§3.7〜§3.9）、[development-rules](../../development-rules.md) §2.1、決定記録（D-TST-08、D-TST-09、D-TST-11、D-EDT-16、D-GI-11、D-PH-14、D-ENG-59）、[batch-files](../../rules/batch-files.md)、規約から作った。受け入れ条件が「三角形の描画」（FR-RHI-02）を使うので、このまとまりの最後（FR-RHI-02 のあと）に置く（D-TST-11）。これができると、`RunTests.bat` の L2 が SKIP でなくなり、02 からの画像テスト（FR-RHI-04、FR-RHI-06、FR-RG-01、FR-RG-04、FR-PRJ-06 など）を、それぞれの要件の中で判定できる。

### 受け入れ条件（仕様書のまま）

1. 三角形の描画（FR-RHI-02）を CLI 1 回（`Runtime.exe --compare`）で合否判定できる。

要件の中身: ヘッドレス実行（`Runtime.exe --scene --frames --capture`。エディタ無しで動く）、画像比較の CLI（平均絶対誤差・最大誤差。`Runtime.exe --compare <候補>` で 1 回の実行で描いて比べる。NVIDIA FLIP は、アップスケーラの選択（FR-RND-08）を作るときに入れる。D-GI-11）、`Tests/RunTests.bat` が L0〜L2 をまとめて実行して 1 つのテキストに結果を出す。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp` | `SDEngine::CommandLineOptions`、`ParseCommandLine()` | `--scene <名前>`、`--frames N`（今ある）、`--capture <PNG のパス>`、`--compare <候補の PNG のパス>`、`--debug-layer`（今ある）、`--gpu-validation`（D-EDT-16）。知らない引数や数でない N は `Result` の失敗で返し、`main` が理由をログに書いて終了コード 2 で終える。D-EDT-16 のほかの引数は、それを使う要件で足す |
| Runtime.exe | `main.cpp`（変える） | — | `--scene` を受けたら、窓もスワップチェーンも作らず、描画先のテクスチャにテストシーンを N フレーム描き、最後のフレームを読み戻す（決めたことの 3）。`--capture` なら PNG に書き、`--compare` なら候補と比べる（下の終了コード） |
| Runtime.exe | `Runtime/Runtime/TestScenes.h/.cpp` | `FindTestScene(std::string_view name)` | テストシーンの名前から描く関数を引く、C++ で組み立てたシーンの表（決めたことの 2、D-TST-09）。今は `test_triangle` だけで、FR-RHI-02 の `TriangleTests` と同じ大きさ（256×256）、頂点、色、クリア色で描く。ほかのシーンは、それを足す要件（`test_textured_quad` は FR-RHI-04 など）で足す（FR-TST-04） |
| Core | `Core/ImageCompare.h/.cpp` | `SDEngine::CompareImages(std::span<const uint8_t> a, std::span<const uint8_t> b, ...)` | 同じ大きさの 2 枚の RGBA8 の画像から、平均絶対誤差と最大誤差（0〜1 の値）を返す。差が 0 か（NFR-03）も分かる。GPU を使わない |
| Asset | `Asset/ImageFile.h/.cpp`（足す） | `LoadImagePng()` | DirectXTex（WIC）で PNG を読み、CPU の画素を返す（D-ENG-53 の (2)）。書き込み（`SaveImagePng()`）は FR-RHI-02 で作った |
| Asset | `Asset/ImageManifest.h/.cpp` | `SDEngine::Asset::ImageManifest` | `Tests/Images/manifest.json`（nlohmann/json）。画像ごとの承認の状態（`approved`）、作ったときの GPU 名とドライバの版（[40_検証](../../仕様書/品質/40_検証.md) §3.4） |
| RenderHardwareInterface | `RenderHardwareInterface/Device.h/.cpp`（足す） | `GetAdapterName()`、`GetDriverVersion()` | マニフェストに書く GPU 名とドライバの版。GPU かドライバが違えば「GOLDEN-STALE」と出すため。NFR-01 の `--print-environment` も使う |
| テスト | `Tests/tolerances.json` | — | 許容値を名前を付けて集める（D-TST-09、FR-TST-05）。画像テストの行（平均絶対誤差 ≤ 1/255、最大誤差 ≤ 8/255）と、FR-RHI-01（±1/255）、FR-RHI-02（±2/255、±1%）で直書きした値 |
| テスト | `Tests/Runtime.Tests/Common/Tolerances.h/.cpp` | `SDEngine::Tests::GetTolerance(name)` | doctest のテストが `tolerances.json` から名前で値を取る（FR-TST-05）。FR-RHI-01 と FR-RHI-02 のテストの直書きを、これに替える |
| テスト | `Tests/RunTests.bat`（変える） | L2 の行 | 下の「`RunTests.bat` の L2」。ASCII だけで書く（[batch-files](../../rules/batch-files.md)） |

`--compare <候補>` の動き（候補のフォルダの `manifest.json` と、その 1 つ上の `tolerances.json` を読む。引数は増やさない）:

| 場合 | 動き | 終了コード |
|---|---|---|
| 誤差が画像テストの許容値以内 | 2 つの誤差をログに書く（PASS） | 0 |
| 許容値を超えた、または Debug Layer のエラーと警告がある | 2 つの誤差と数をログに書く（FAIL） | 1 |
| 引数の誤り、シーンが無い、ファイルが読めない | 理由をログに書く | 2 |
| マニフェストの GPU 名かドライバの版が今と違う | 誤差は書くが合否にしない（GOLDEN-STALE。§3.4） | 4 |
| 描くのに要るデータが無い（Sponza など。`Tools/GetSponza.ps1` で取っていない） | 理由をログに書く（`RunTests.bat` は理由付きの SKIP に数える） | 5 |
| 候補が無い | 描いた画像を候補として書き、マニフェストに `approved: false` と今の GPU 名、ドライバの版で項目を足す（承認待ちに数え、FAIL にしない） | 4 |
| 候補はあるが、マニフェストに項目が無い | 比べたうえで、今の GPU 名とドライバの版で項目（`approved: false`）を足す。終了コードは比べた結果 | 0 か 1 |

- 終了コード 3 は使わない。`std::abort()`（アサートの失敗、捕まえていない例外。D-ENG-48）の終了コードが 3 なので、`RunTests.bat` は 3 を FAIL（落ちた）として扱う（終了コードの全体は D-ENG-57）。

`RunTests.bat` の L2:

- `Tests\Images\*.png` の各画像について、`Runtime.exe --scene <ファイル名> --frames <N> --compare <その PNG> --debug-layer --gpu-validation` を回し、終了コードで PASS / FAIL / GOLDEN-STALE を出す（`--gpu-validation` はいつも付ける。NFR-02 の決めたことの 1）。画像とマニフェストの項目が 1 対 1 であることは、L1 のマニフェストの検査が保証する（FR-TST-04）。
- マニフェストの `approved: false` の数を「承認待ち」として出す（FAIL にしない）。SKIP は PASS に数えず、理由付きで別に数える（§3.5）。
- 決定性の検査（NFR-03）: 同じシーンを 1 回目は `--capture`（`Build/` の下）で、2 回目は `--compare <1 回目の PNG>` で描き、差が 0 かを出す。

- 候補と golden は、マニフェストの `approved` で区別する（FR-TST-04。[40_検証](../../仕様書/品質/40_検証.md) §2）。承認は、すべて作り終えたあとにまとめて利用者が行う（D-PH-09）。
- `TestScenes` は、シーンのファイル（「エディタ側のデータ保持」FR-ECS-06、「シーンの保存と読み込み」FR-EDT-09。03）ができたら、`Tests/Scenes/<名前>.scene`（Unity と同じ YAML）を読む形に置き換える（D-TST-09、D-ENG-59）。

### 手順

1. `CompareImages` のテスト（下の 1、GPU を使わない）を書いて失敗を確かめてから作る。
2. `LoadImagePng` と `ImageManifest` を作る。PNG の書き込みと読み込みの往復、マニフェストの読み書きをテストで確かめる（下の 2）。
3. `CommandLine` と `TestScenes` を作り、`Runtime.exe --scene test_triangle --frames 1 --capture Build/<一時の PNG>` で PNG が書かれることを確かめる。
4. `--compare` を作る。`Runtime.exe --scene test_triangle --frames 1 --compare Tests/Images/test_triangle.png --debug-layer --gpu-validation` を 1 回回し、FR-RHI-02 が書いた候補と比べて終了コード 0 になること、マニフェストが作られて `test_triangle` の項目が入ることを確かめる（受け入れ条件 1）。候補を `Build/` に写して 1 画素だけ大きく変えた PNG で終了コード 1、マニフェストの GPU 名を試験用に変えて終了コード 4（GOLDEN-STALE。D-ENG-57）になることも確かめ、元に戻す。
5. （FR-TST-05 の作業）`Tests/tolerances.json`、`Tolerances.h/.cpp`、ハッシュの検査（下の 3）を作り、FR-RHI-01 と FR-RHI-02 のテストの直書きの許容値を移す。[40_検証](../../仕様書/品質/40_検証.md) §3.9 に最初の行（対象「tolerances.json を作った」、理由「FR-TST-05」、ハッシュ）を足し、docs の検査（[wiki](../../rules/wiki.md)）を回す。
6. （FR-TST-04 の作業）マニフェストの検査（下の 4）を作る。
7. `RunTests.bat` の L2 を作り、L2 の行の「not implemented yet」を消す。
8. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Core/`、`Tests/Runtime.Tests/Asset/`、`Tests/Runtime.Tests/Common/`）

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

// Common/TolerancesHashTests.cpp（FR-TST-05。L1）
TEST_CASE("tolerances.json matches the hash in the last row of the change history")
{
    // Tests/tolerances.json のバイト列の SHA-256（16 進の小文字。Windows の BCrypt で計算）と、
    // docs/仕様書/品質/40_検証.md §3.9 の表の最後の行のハッシュ列が一致する
}

// Asset/ImageManifestConsistencyTests.cpp（FR-TST-04。L1）
TEST_CASE("every image in Tests/Images has a manifest entry and every entry has an image")
{
    // manifest.json の項目と Tests/Images/*.png が 1 対 1 で、各項目に approved、GPU 名、ドライバの版がある
}
```

- 平均絶対誤差を、全チャンネルの平均にするか、画素ごとの最大の平均にするかは、実装で確かめること（下）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 三角形を CLI 1 回で合否判定できる | 手順 4 の `Runtime.exe --compare` を 1 回実行し、終了コードと 2 つの誤差を見る。わざと違う画像で終了コード 1、GPU 名を変えたマニフェストで 4（GOLDEN-STALE。D-ENG-57）になる | CLI の出力と終了コード（`Build/test-log.txt`） |
| `RunTests.bat` が L0〜L2 を 1 つのテキストに出す | `Tests\RunTests.bat` を Debug と Release で実行する | `Build/test-results.txt` の L2 の行（SKIP でない）、承認待ちの数の行、決定性の行 |
| 誤差の計算 | `ImageCompareTests` | doctest の結果 |
| PNG とマニフェスト | `ImageFileTests`、`ImageManifestConsistencyTests` | doctest の結果 |
| 許容値のハッシュ（FR-TST-05） | `TolerancesHashTests`。`tolerances.json` を 1 文字変えて FAIL になることを確かめて戻す | `Build/test-results.txt` の 2 回分の行 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 平均絶対誤差の定義（全画素の全チャンネルの差の平均）。D-TST-04 の値（≤ 1/255）が、この定義で意味を持つか。
- ドライバの版を `IDXGIAdapter::CheckInterfaceSupport` で取れるか。
- `--gpu-validation` を付けた L2 の時間。遅くて回らないときは、測った時間を記録して利用者に聞く（NFR-02）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. このまとまりの中の順番は、FR-TST-02 → FR-RHI-01 → FR-RHI-02 → FR-TST-01（D-PH-14、D-TST-11）。おすすめの案（2 番目に移す）は、受け入れ条件が FR-RHI-02 を使うので採らず、決定記録に従った。02 からの画像テストは、それぞれの要件の中でこの CLI で判定する。
2. `--scene` のシーンは、Runtime.exe の中に、テストシーンの名前と描く関数の表を C++ で持つ。シーンのファイル（FR-ECS-06、FR-EDT-09）ができたら、`Tests/Scenes/<名前>.scene` に置き換える（D-TST-09。拡張子と形式は D-ENG-59 で変えた）。
3. `--scene` を受けたら、窓もスワップチェーンも作らず、描画先のテクスチャに描いて読み戻す（D-TST-08 のテストと同じ形。無人の実行でも止まらない）。
4. 画像比較の CLI は Runtime.exe のオプション `--compare <候補>` にし、描く、読み戻す、比べるを 1 回の実行で行う（D-EDT-16）。
5. 画像は `Tests/Images/<シーン名>.png` に置いて Git に入れる（D-TST-09）。FR-RHI-02 の候補は FR-RHI-02 の中で書き、マニフェストはこの要件で作る（D-TST-11）。
6. `Tests/tolerances.json` をこの要件で作り、画像テストの行の 2 つの値を置いて `--compare` が読む。ハッシュの検査と §3.9 の最初の行は、FR-TST-05 の作業として同じときに足す（FR-TST-05 の決めたことの 1、3）。
