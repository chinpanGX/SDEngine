# FR-TOON-04 トゥーンのアウトライン

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2 とその注）、D-TOON-03、Q-TOON-05（アウトラインの法線）、D-RND-01 のパス 10、D-RND-10（アウトラインは深度とモーションベクトルを書く）、D-TST-11、D-TST-12、D-ENG-52、[coding-style](../../rules/coding-style.md) から作った。名前は FR-TOON-02、FR-TOON-03 の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

幅モードごとの画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| 共通ヘッダ（C++ と HLSL） | `Runtime/Shaders/MToonOutline.h` | `MToonOutlineOffset()` | outlineWidthMode（none / worldCoordinates / screenCoordinates）ごとの、頂点を法線方向に動かす量。worldCoordinates はワールドの長さ（m）で `outlineWidthFactor × 幅テクスチャの G`。screenCoordinates は `VRMC_materials_mtoon` 1.0 の式（画面の縦の大きさに対する割合を、クリップ空間で法線の向きにずらす）。C++ のテストと HLSL が同じ関数を読む（FR-TOON-02 の `MToonShading.h` と同じ置き方） |
| RenderPipeline | `RenderPipeline/Toon/ToonOutlinePass.h/.cpp` | `SDEngine::RenderPipeline::ToonOutlinePass` | パス 10。Toon Forward（パス 9）の後に、トゥーンのメッシュ（OPAQUE と MASK だけ。BLEND の物体は描かない。決めたこと 5）の裏面を、法線方向に膨らませて描く（D-TOON-03）。Scene Color に加えて、深度とモーションベクトルも書く（D-RND-10）。outlineWidthMode が none のマテリアルは描かない（描くかどうかは `ShouldDrawOutline(outlineWidthMode, alphaMode)` の 1 か所で決める。決めたこと 6）。`ToonRenderFeature`（FR-TOON-03）が登録する |
| シェーダ | `Runtime/Shaders/MToonOutline.hlsl` | `VSMain`、`PSMain` | `MToonOutlineOffset()` で膨らませ、表面を捨てて裏面だけを描く（前面カリング）。色は `outlineColorFactor` を、`outlineLightingMixFactor` で光（FR-TOON-02 の `MToonDirectLight()` の光の色）と混ぜる。膨らませた位置の今と前のフレームの差から、パス 9 と同じ形式のモーションベクトルを出す（物体が動かない間は、前のフレームのワールド行列は今と同じ） |
| Asset | `Asset/Vrm/VrmImporter.cpp`（足す。条件つき） | — | ハードエッジで線が切れたときだけ、読み込み時に平均した法線を別の属性に焼く（Q-TOON-05。まずは頂点の法線を使う）。この要件では作らず、線が切れたかを画像で見て、切れていれば作る |
| テスト | `Tests/Runtime.Tests/RenderPipeline/OutlineWidthTests.cpp` | — | 下のテストコード 1 |
| テスト | `Tests/Runtime.Tests/RenderPipeline/OutlineDepthMotionTests.cpp` | — | 下のテストコード 2（doctest の GPU のテスト。D-TST-11） |
| ツール | `Tools/Make-ToonOutlineVariants.ps1` | — | 決めたこと 4 の派生のコピー（`Build/TestData/Toon/`。Git に入れない）を書く。`-WriteScenes` を付けたときだけ、下の 6 つのシーンも書く（決めたこと 6） |
| テストシーン | `Tests/Scenes/test_toon_outline_<幅モード>_<near|far>.scene` の 6 つ（分け方は FR-TOON-02 の決めたこと 4。モデルは決めたこと 4 の派生のコピー） | — | `test_toon` と同じモデルと配置で、outlineWidthMode だけを変えた none / worldCoordinates / screenCoordinates の 3 通りを、カメラの距離 2 通りで（決めたことの 2）。near は `test_toon_upper_body.scene`、far は `test_toon_full_body.scene` の YAML を写し、同梱のモデルの GUID を派生のコピーの固定の GUID に置き換えたもの。`Make-ToonOutlineVariants.ps1 -WriteScenes` で書いて Git に入れる（D-TST-15。決めたこと 6） |

- シェーダは `Runtime/Shaders/` に置き、ビルドで `Build/bin/<構成>/Shaders/` にコピーする（D-ENG-52）。
- BLEND のトゥーンの物体（パス 13 で描く。D-PH-15）には、アウトラインを描かない（決めたこと 5）。
- TAA でのにじみは、モーションベクトルを書いたうえで TAA の通常の近傍クランプで扱う。暫定で特別な対策を入れず、コントラストを測って記録するのは、「TAA とジッタ」（FR-RND-06）のときに行う（§2 の注）。

### 手順

1. `MToonOutline.h` の空の関数と、テスト 1 を先に書いて失敗を確かめる。式を書いてテスト 1 を通す。
2. `ToonOutlinePass` と `MToonOutline.hlsl` を作り、`ToonRenderFeature` から登録する。
3. テスト 2（深度とモーションベクトル）を通す。
4. `Make-ToonOutlineVariants.ps1 -WriteScenes` で派生のコピーと 6 つのシーンを作り、読み込みのテストで開けることを確かめて、シーンを Git に入れる（決めたこと 6）。幅モードごとの画像を描き、候補を作る（承認待ち）。モデルの線が切れていないかを画像で見て、切れていれば Q-TOON-05 の平均した法線を作る。
5. FR-TOON-02 の `test_toon` の候補との差を見る（変わったら、未承認の候補を作り直し、40_検証 §3.9 の変更履歴に書く。決めたこと 3）。
6. `RunTests.bat` を回す。

### テストコード

```cpp
// RenderPipeline/OutlineWidthTests.cpp（L1。CPU）
TEST_CASE("worldCoordinates moves the vertex by width factor x texture G along the normal in meters")
{
    const float3 offset = MToonOutlineOffsetWorld(/*normal_ws=*/{0, 0, 1}, /*width_factor=*/0.01f, /*width_texture_g=*/0.5f);
    CHECK(offset.z == doctest::Approx(0.005f));
}

TEST_CASE("screenCoordinates keeps the same width in pixels at two camera distances")
{
    // 距離 1 m と 4 m で、膨らませたあとの頂点を画面に射影し、元の頂点との距離（ピクセル）が同じ
}

TEST_CASE("none and BLEND do not draw the outline")
{
    using SDEngine::RenderPipeline::ShouldDrawOutline;
    CHECK_FALSE(ShouldDrawOutline(OutlineWidthMode::None, AlphaMode::Opaque));           // 幅モードが none
    CHECK_FALSE(ShouldDrawOutline(OutlineWidthMode::WorldCoordinates, AlphaMode::Blend)); // BLEND（決めたこと 5）
    CHECK(ShouldDrawOutline(OutlineWidthMode::WorldCoordinates, AlphaMode::Opaque));
    CHECK(ShouldDrawOutline(OutlineWidthMode::ScreenCoordinates, AlphaMode::Mask));
}

// RenderPipeline/OutlineDepthMotionTests.cpp（doctest の GPU のテスト。D-TST-11。D-RND-10）
TEST_CASE("the outline pass writes depth and motion vectors on outline pixels")
{
    // 球に worldCoordinates のアウトラインを付け、2 フレーム目で球を既知の速さで動かして描く。
    // 球の外側のアウトラインだけの画素で、深度が 0（クリア値）でなく、モーションベクトルが動かした量（UV の単位）になる
    CHECK((*device)->GetDebugMessageCount() == 0);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 幅モードごとの画像テスト | `test_toon` と同じモデルと配置で、マテリアルの outlineWidthMode だけを変えた none / worldCoordinates / screenCoordinates の 3 枚を、カメラの距離 2 通りで、ヘッドレス実行（FR-TST-01）で描き、候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| （補助）膨らませる量 | テストコード 1（L1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行 |
| （補助）深度とモーションベクトル | テストコード 2（doctest の GPU のテスト。D-TST-11） | 同上 |
| （共通）Debug Layer | エラーと警告が 0（NFR-02） | `Build/test-log.txt` |

### 先に要るもの

- MToon のシェーディング（FR-TOON-02）、トゥーンの描画経路とアルファ（FR-TOON-03）

### 実装で確かめること

- screenCoordinates の式（`VRMC_materials_mtoon` 1.0 の仕様と UniVRM の MToon10 の実装）で、画面の縦横比と縦の画角をどう掛けるか。仕様の文に合わせ、UniVRM と違えば報告する。
- 同梱のモデルで、ハードエッジで線が切れるか（Q-TOON-05）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. アウトラインのパスは、深度とモーションベクトルを書く（16 の注に合わせる。D-RND-10 で 12 のパス表と注は直してある）。
2. 幅モードごとの画像テストは、`test_toon` と同じモデルと配置で、マテリアルの outlineWidthMode だけを変えた 3 枚を描く。worldCoordinates と screenCoordinates の差が見えるよう、カメラの距離を 2 通りにする。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: アウトラインで `test_toon_upper_body` と `test_toon_full_body`（FR-TOON-02）の候補が変わるときは、D-TST-12 の (2)（切れない）として、未承認の候補を作り直し、[40_検証](../../仕様書/品質/40_検証.md) §3.9 の変更履歴に書く。Toon の RenderFeature にアウトラインを切る設定は足さない。理由: UniVRM との見比べ（L3）はアウトライン込みで行うので、候補もアウトライン込みが自然で、設定を増やさずに済む。
4. 自己解決（D-PH-31）: 幅モードごとの画像は、同梱のモデルの `.vrm` を書き換えず、そこから outlineWidthMode だけを書き換えた派生のコピーを 3 つ作って描く。生成のスクリプト（`Tools/Make-ToonOutlineVariants.ps1`）が、同梱のモデルの GLB の JSON の `VRMC_materials_mtoon` の outlineWidthMode をすべて none / worldCoordinates / screenCoordinates に替えたコピーを `Build/TestData/Toon/`（Git に入れない）に書き、固定の GUID の `.meta` を付ける。`RunTests.bat` は L2 の前にこのスクリプトを回し、テストの実行は `--asset-root Build/TestData`（FR-RND-01 の決めたこと 7）を足す（マニフェストの `args`。FR-ANIM-02 の決めたこと 3）。`.meta` の上書きの値（FR-TOON-07）を先に作る案は、同じ `.vrm` に `.meta` が 1 つしかなく、画像ごとに値を変えられないので採らない。理由: 決めたこと 2 の「`test_toon` と同じモデル」のままで、FR-TOON-07 を待たずに作れ、幅モード以外の値を変える画像もスクリプトの表に足すだけで作れる。
5. 自己解決（D-PH-31）: BLEND のトゥーンの物体には、アウトラインを描かない（パス 10 が描くのは OPAQUE と MASK だけ）。描くかどうかの判定は `MToonOutline.h` の 1 つの関数 `ShouldDrawOutline(outlineWidthMode, alphaMode)` に置く（引数は決めたこと 6 で直した）。理由: UniVRM の MToon10 の透明のアウトラインの扱いを確かめたあと、パス 13 の中で物体の直前に描く形へ、この関数とパス 13 の登録だけで移れる。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

6. 幅モードごとの 6 つのシーンは、D-TST-15 のとおり YAML を書いて作り、Git に入れる。手で 6 つを書かず、`Tools/Make-ToonOutlineVariants.ps1 -WriteScenes` が、near は `test_toon_upper_body.scene`、far は `test_toon_full_body.scene`（FR-TOON-02 の 2 つのカメラ。決めたこと 2 のカメラの距離 2 通りに当てる）の YAML を写し、同梱のモデルの GUID（`.vrm.meta` から読む）を、幅モードごとの派生のコピーの固定の GUID に置き換えて書く。シーンが指す派生のコピーは、決めたこと 4 のとおり `Build/TestData/Toon/` の生成物（Git に入れない）のままで、`RunTests.bat` は L2 の前に `-WriteScenes` なしでスクリプトを回してモデルだけを作る。スキニング（FR-TOON-05）で `test_toon_upper_body.scene` と `test_toon_full_body.scene` を置き直したときは、同じスクリプトを `-WriteScenes` で回して 6 つを作り直し、候補との差が 0 であることを確かめる（D-TST-12 の (1)。FR-TOON-05 の決めたこと 4）。描くかどうかの判定は `ShouldDrawOutline(outlineWidthMode, alphaMode)` の 2 つの引数にする（テストコードの `ShouldDrawOutline(OutlineWidthMode::None)` と決めたこと 5 の `ShouldDrawOutline(alphaMode)` が食い違っていたので、1 つの関数に両方の条件を集めた）。理由: 新しく作るのは既に決めたスクリプトの 1 つの切り替えだけで、元の 2 つのシーンを直せば 6 つが同じ形で付いてくる。判定を 1 か所に保ったまま、none と BLEND の両方をテストできる。
