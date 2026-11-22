# FR-ANIM-01 アニメーションクリップの読み込み

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、Q-ANIM-01（`.vrma`）、Q-ANIM-02（補間）、D-AST-04、D-ENG-53（`.vrma` は GUID と .meta の対象で `t:AnimationClip`。読み込みは Asset）、D-CNV-01、[43_資材](../../仕様書/キャラクター/43_資材.md) §3（歩行の `.vrma` の中身）、[coding-style](../../rules/coding-style.md) から作った。名前は FR-TOON-01 の作業の計画と、「Project のフォルダツリーとアセット一覧」（FR-PRJ-01）、「Project の検索」（FR-PRJ-07）に合わせた。

### 受け入れ条件（仕様書のまま）

CPU テスト: ボーンごとのキーフレームが読める

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Asset | `Asset/Vrm/VrmaImporter.h/.cpp` | `SDEngine::Asset::ImportVrma(std::string_view path)` | `.vrma`（VRM Animation。glTF のバイナリ）を cgltf で読み、`Result<AnimationClip>` を返す。`VRMC_vrm_animation` の `humanoid.humanBones`（Humanoid のボーン名からノードの番号）と、glTF の `animations` のチャンネル（`rotation` と `translation`）を読む。座標は Z を反転する（D-CNV-01。回転は (x, y, −z, −w) と同じ変換、移動は z を反転）。CPU のデータを返す（D-ENG-53）。`STEP` と `CUBICSPLINE` の補間のチャンネルがあれば、理由を付けて失敗を返す（Q-ANIM-02） |
| Asset | `Asset/Vrm/AnimationClip.h/.cpp` | `SDEngine::Asset::AnimationClip`、`BoneTrack` | ボーンごとのトラック（`HumanoidBoneName`。FR-TOON-01 の `HumanoidBone.h` と共有）。トラックは回転のキー（時刻、クォータニオン）と移動のキー（時刻、位置）を別に持つ。レストの姿勢（`.vrma` のノードのローカルの回転と移動。体格の変換（FR-ANIM-02）で使う）。`GetLength()` は全チャンネルのキーの時刻の最大値（FR-ANIM-02 の len） |
| Editor.Core | `Project/AssetTypeResolver.cs`（FR-PRJ-01 で `.vrma` を AnimationClip にしてある） | — | 足すものは無い。`t:AnimationClip` で当たることと、`.meta` ができることをテストで確かめる（[26_Project](../../仕様書/エディタ/26_Project.md) §3.5、D-ENG-53） |
| Editor.Core | `Assets/MetaFile.cs`（FR-PRJ-05） | — | `.vrma` の `.meta` のインポータの欄（D-ENG-53 の (1)）。FR-PRJ-05 で足していなければ足す |
| テスト | `Tests/Runtime.Tests/Asset/VrmaImporterTests.cpp` | — | 下のテストコード |
| テスト | `Tests/Editor.Tests/Project/ProjectSearchTests.cs`（足す） | — | 同梱の `.vrma` が AnimationClip の種類で並び、`t:AnimationClip` で当たり、`.meta` ができる |

- アイドルの `.vrma` は、このまとまりに着手する前に別の作業として置く（FR-AST-01 の「アイドルの用意」）。置いてあれば、同じテストで読めることも確かめる。
- Animator の Clips（FR-ANIM-02）は、`.vrma` を GUID のアセット参照で持つ。
- 補間（位置は線形、回転は球面線形。Q-ANIM-02）は、再生位置の姿勢を求めるとき（FR-ANIM-02 の `SampleClip()`）に使う。この要件ではキーを読むまで。

### 手順

1. テスト（下の 1〜3）を先に書き、空の `ImportVrma()` で失敗を確かめる。
2. `ImportVrma()` を作る。glTF の部分は FR-TOON-01 で切り出した cgltf の内部関数を使う。
3. テストを通す。アイドルが置いてあれば、テスト 4 も足す。
4. C# の `ProjectSearchTests` に `.vrma` の行を足して通す。

### テストコード（`Tests/Runtime.Tests/Asset/VrmaImporterTests.cpp`）

```cpp
TEST_CASE("per-bone keyframes of the bundled walk match the values read directly from the file")  // 受け入れ条件
{
    const auto path = AssetsPath("Motions/Walk/walk_normal_002.vrma");
    const auto clip = SDEngine::Asset::ImportVrma(path);
    REQUIRE(clip.has_value());
    const GlbContents expected = ReadGlbDirectly(path);  // JSON とバイナリのチャンクを直接読む（cgltf を使わない。FR-TOON-01 のヘルパ）
    REQUIRE(clip->tracks.size() == expected.humanoid_channels.size());
    for (const auto& track : clip->tracks)
    {
        const auto& channel = expected.FindByBone(track.bone);
        CHECK(track.rotation_keys.size() == 31);                              // 43_資材 §3: キー 31 個
        CHECK(track.rotation_keys.front().time == 0.0f);
        CHECK(track.rotation_keys.back().time == doctest::Approx(1.0f));        // 0〜1.0 秒
        CHECK(track.rotation_keys[10].value == FlipZ(channel.rotations[10]));   // いくつかのキーの値（Z を反転したもの）
    }
    CHECK(clip->GetLength() == doctest::Approx(1.0f));
}

TEST_CASE("translation keys are read for the bones that have translation channels")
{
    // 移動のキーを持つトラックの並びと値を、ファイルから直接取ったものと比べる（Hips の位置は FR-ANIM-02 の腰の倍率で使う）
}

TEST_CASE("STEP and CUBICSPLINE channels are rejected with a reason")  // Q-ANIM-02
{
    // テストの中で組み立てた最小の .vrma（STEP の回転チャンネル 1 本）。失敗の理由に "STEP" を含む
}

TEST_CASE("the idle clip is read when it has been placed")  // アイドルを置いたら足す（FR-AST-01）
{
}
```

- 「31 個」「0〜1.0 秒」「LINEAR だけ」は [43_資材](../../仕様書/キャラクター/43_資材.md) §3 の確認済みの値で、テストではファイルから数えた値とも比べる（数を埋め込むのは、43 に書いた値と食い違ったら気づくため）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| ボーンごとのキーフレームが読める | `Assets/Motions/Walk/walk_normal_002.vrma` を読み、ボーンごとのキーの数（31 個）、時刻の範囲（0〜1.0 秒）、補間（LINEAR）と、いくつかのキーの値を、ファイルの JSON とバイナリから直接取った値と比べる（L1。[43_資材](../../仕様書/キャラクター/43_資材.md) §3 の確認済みの値） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行と、`Build/test-log.txt` |
| （補助）Project に並ぶ | Project の ViewModel テストで、`.vrma` が AnimationClip の種類で並び、`t:AnimationClip` で当たり、`.meta` ができることを確かめる（L1） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |

### 先に要るもの

- 同梱の歩行の `.vrma`（`Assets/Motions/Walk/`）。ファイルはすでにその場所にある（[43_資材](../../仕様書/キャラクター/43_資材.md) §3.1。FR-AST-01 の作業の計画で 2026-11-22 に確かめた）。表で後ろの資材の同梱（FR-AST-01）は、置き場所の検査スクリプトを作るもので、この要件の前提ではない（D-PH-14）
- VRM 1.0 の読み込み（FR-TOON-01。cgltf の読み込みと Humanoid のボーンの対応を共有する）
- Project のフォルダツリーとアセット一覧（FR-PRJ-01）、GUID と .meta（FR-PRJ-05）、Project の検索（FR-PRJ-07）

### 実装で確かめること

- 歩行の各チャンネルのキーの数がすべて 31 か（43 の「キー 31 個」がチャンネルごとの数か、全体の数か）。チャンネルごとに違えば、ファイルから数えた値で比べ、43 の記述との違いを報告する。
- クォータニオンの Z の反転の式（(x, y, −z, −w) か (−x, −y, z, w)。どちらも同じ回転）を、FR-TOON-01 のノードの回転の反転と同じ関数にする。

### 確認したいこと

なし（2026-11-22 の確認したことは、下の決めたことに移してある）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `.vrma` は GUID と .meta（FR-PRJ-05）の対象に入れ、検索の種類名は Unity と同じ `t:AnimationClip` にする（D-ENG-53 で決まり、26_Project は直してある）。
