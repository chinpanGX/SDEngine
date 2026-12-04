# FR-ANIM-02 Animator コンポーネントとボーン更新

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2 とその注、§4 の S-16）、D-ANIM-01、D-ANIM-04、Q-ANIM-02〜04、Q-ANIM-06、FR-ECS-07、D-ECS-06、D-ECS-07、D-ECS-09（「再生中だけ」のシステム）、D-EDT-14、D-ENG-37、D-TST-09、D-ENG-59、[40_検証](../../仕様書/品質/40_検証.md) の FR-TST-01 の引数（`--animation-time`）と §3.8 の `test_animation_pose`、[coding-style](../../rules/coding-style.md)、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は「システムの自己登録と毎フレーム実行」（FR-ECS-03）、「経過時間と Time Scale」（FR-TIME-03）、「ヘッドレス実行と画像比較 CLI」（FR-TST-01）、FR-TOON-05 の作業の計画に合わせた。

### 受け入れ条件（仕様書のまま）

(1) 時間 t でのボーンの姿勢が CPU 参照値（double で計算）と一致する: ローカル回転のクォータニオン（q と −q は同じとみなす）が成分ごとに ≤ 1e-5、移動が ≤ 1e-5 m（D-TST-04 の「Volume のブレンド（CPU）」と同じ種類）。(2) デモのキャラクター（レストに回転を持つ）に歩行を当て、時刻 t の各 Humanoid ボーンのローカル回転が、VRM Animation の仕様の変換式で double で求めた値と ≤ 1e-5。Hips の位置が `.vrma` の値 × (モデルの腰の高さ / `.vrma` のレストの腰の高さ) と ≤ 1e-5 m（2026-11-20 の実測で 0.9081 / 0.9399。テストの中でファイルから計算し、数値を埋め込まない）。(3) ループ: 歩行で t = 1.0 と t = 0 の姿勢が一致し、t = 1.0 + ε が t = ε と一致する。(4) 時間を固定した画像テスト `test_animation_pose`（D-TST-04 の画像テスト行）。(5) 足が地面に着くか: 上の式どおりで進め、`test_animation_pose` で足の最下点の高さを測って記録する。暫定値（案）で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。ずれが大きければ、変換スクリプト（`Tools/AssetConvert/`）の当てはめを直す

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Animator.h` | `SDEngine::Scene::Animator` | `enabled`、`clips`（`.vrma` のアセット参照の並び。`assetType` は AnimationClip）、`current_clip`（`int32_t`、0 始まり、既定 0）、`speed`（float、既定 1.0、`min` 0）、`loop`（bool、既定 true）。型情報を登録する（`SDENGINE_COMPONENT`。FR-ECS-05）。キャラクターの根のエンティティ（VRM を置いたときの根）に付ける |
| Scene | `Scene/AnimatorPlaybackState.h` | `SDEngine::Scene::AnimatorPlaybackState` | 再生位置（秒、double）と、結び付けたボーンのエンティティのハンドル（Humanoid のボーン名ごと）と、使うクリップの参照。ランタイム専用（`runtimeOnly`。型情報に載せず、保存しない）。停止でシーンを送り直すときに消える（D-EDT-14。決めたことの 2） |
| Scene | `Scene/AnimatorSystem.h/.cpp` | `SDEngine::Scene::AnimatorSystem` | Simulation の段階で、Transform のシステム（`TransformSystem`）の前に動く（D-ECS-06、D-ECS-07）。動く時の区別は「再生中だけ」（D-ECS-09）。`FrameTime::delta_seconds`（Time Scale を掛けたあと。FR-TIME-03）× Speed で再生位置を進め、今のクリップ 1 本を `SampleClip()` と `RetargetHumanoid()` でボーンの Transform に書く（D-ANIM-01、D-ANIM-04）。初めて動くときに、根の下の `VrmNodeReference`（FR-TOON-05）と VRM の Humanoid のボーンの対応（FR-TOON-01）から、ボーンのエンティティを結び付ける。停止中は動かず、シーンに保存したポーズのまま（Q-ANIM-04）。毎フレームのヒープ確保をしない（D-ENG-37） |
| Scene | `Scene/Animation/ClipSampler.h/.cpp` | `SDEngine::Scene::SampleClip()`、`WrapClipTime()` | 再生位置 t の姿勢（Humanoid のボーンごとの、正規化されたローカル回転と Hips の移動）を求める。補間は位置が線形、回転が球面線形（Q-ANIM-02）。`WrapClipTime()`: len は全チャンネルのキーの時刻の最大値（`AnimationClip::GetLength()`。FR-ANIM-01）。Loop のときは t mod len（len ちょうどは 0 として最初のキーを使う）。最後と最初のキーが同じクリップでも同じ姿勢を 2 回描かない（t mod len が len にならないので、最後のキーの姿勢は描かない）。Loop でないときは len で止める |
| Scene | `Scene/Animation/HumanoidRetarget.h/.cpp` | `SDEngine::Scene::RetargetHumanoid()`、`HumanoidRestPose` | VRM Animation の仕様の変換式 `B.LocalRotation = L · W⁻¹ · NormalizedLocalRotation · W` で、モデルのレストの回転を吸収する（式はハミルトン積の表記。L はボーンのローカルのレスト回転、W はボーン自身のワールドのレスト回転。エンジンの行ベクトルの順に直すと `L · Wp · N · Wp⁻¹`（Wp は親のワールドのレスト回転）で、three-vrm の VRMHumanoidRig と同じ。2026-12-04、利用者の答え「計画に注記を足す」）。Hips の位置に（モデルの腰の高さ / `.vrma` のレストの腰の高さ）を掛ける（Q-ANIM-06）。`HumanoidRestPose` は、モデル（VRM）と `.vrma` のレストの姿勢から、式の L と W と腰の高さを前もって求めて持つ。式の積は、VRM Animation の仕様（`how_to_transform_human_pose.md`）と同じく、右から当てる（Unity の `*`、DirectXMath の `XMQuaternionMultiply(a, b)` なら b · a）。式の W はそのボーン自身のレストのワールド回転で、W = P · L（P は親のレストのワールド回転）なので、式は P⁻¹ · N · P · L と同じになる。コードは P（`parent_world_rotation`）を持ち、この形で計算してよい。テストの正解（`ApplyWalkWithFormula`）は、仕様の式のまま W で計算し、コードと別の形で確かめる |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`、`main.cpp`（足す） | `--animation-time <秒>`、`--play` | `--animation-time`: ヘッドレス実行（FR-TST-01）で Animator の再生位置を固定する（[40_検証](../../仕様書/品質/40_検証.md) の引数の一覧にある）。再生はせず、全部の Animator にその時刻の姿勢を 1 回当てて描く。数でない値は終了コード 2（D-ENG-57）。`--play`: 起動したら再生の状態にする（`PlayController::SetState(Playing)` だけの最小の形。下の動作検証のヒープ確保の行が使う。決めたこと 4） |
| Editor.Core | `Inspector/AnimatorInspectorViewModel.cs` | `SDEngine.Editor.Core.Inspector.AnimatorInspectorViewModel` | S-16 の Animator。Clips は Unity の配列の見せ方（要素の数、要素ごとのアセット参照の欄（FR-INS-07）、「+」で末尾に空の要素を足し、「−」で選んだ要素を消す。並べ替えは作らない）。Current Clip、Speed（0 以上）、Loop。変更はコマンドにして Undo に積み、ランタイムへ送る（`SetFieldsCommand`。FR-EDT-08）。再生位置は出さない |
| Editor | `Editor/Inspector/AnimatorInspectorView.xaml` | — | S-16 の Animator の並び |
| テスト | `Tests/Runtime.Tests/Scene/ClipSamplerTests.cpp`、`HumanoidRetargetTests.cpp`、`AnimatorSystemTests.cpp` | — | 下のテストコード |
| テスト | `Tests/Editor.Tests/Inspector/AnimatorInspectorViewModelTests.cs` | — | Clips の「+」「−」と既定値。再生位置が Inspector に出ないこと |
| テストシーン | `Tests/Scenes/test_animation_pose.scene` | — | 同梱のモデルに歩行を当てた Animator（Clips[0] が歩行）。カメラは全身と足元が入る位置。`--animation-time 0.5` で歩行の t = 0.5 秒の姿勢を描く（決めたことの 1） |

- 範囲の外の Current Clip の扱いと、再生中のクリップの切り替えは「再生中のクリップの切り替え」（FR-ANIM-04。「再生中の操作」で作る）で作る。この要件では、Current Clip が範囲の中で、要素にクリップが入っているときだけボーンを動かす。
- 体格の変換の L と W は、VRM Animation の仕様の定義に従う（仕様の該当の節をコードのコメントに書く）。

### 手順

1. `SampleClip()`、`WrapClipTime()` と、そのテスト（下の 1、3）を作る。テストを先に書き、空の関数で失敗を確かめる。
2. `HumanoidRestPose`、`RetargetHumanoid()` と、そのテスト（下の 2）を作る。
3. `Animator`、`AnimatorPlaybackState`、`AnimatorSystem` を登録し、テスト 4、5 を通す。型情報の列挙と実行順の一覧に出ることも確かめる（FR-ECS-07 の決めたことの 1）。
4. `--animation-time` を足し、`test_animation_pose.scene` をシーンの YAML（02_規約 §3.4）を直接書いて作り（同梱のモデルを置き、Animator を付けて Clips[0] に歩行を入れる。D-TST-15）、読み込みのテストで開けることを確かめて Git に入れる。ヘッドレス実行で描いて候補を作る（承認待ち）。
5. 足の最下点の高さを測るテスト（下の 6）で値を記録する。
6. `AnimatorInspectorViewModel` と画面を作り、テストを通す。
7. `RunTests.bat` を回す。

### テストコード

```cpp
// Scene/ClipSamplerTests.cpp（受け入れ条件 (1)、(3)。L1）
TEST_CASE("sampled bone pose at time t matches the double reference within 1e-5")  // (1)
{
    const auto clip = SDEngine::Asset::ImportVrma(AssetsPath("Motions/Walk/walk_normal_002.vrma"));
    REQUIRE(clip.has_value());
    for (const double t : {0.0, 0.0167, 0.25, 0.5, 0.731, 0.99})
    {
        const auto actual = SDEngine::Scene::SampleClip(*clip, static_cast<float>(t), /*loop=*/true);
        const auto expected = SampleClipDouble(*clip, t);  // テストの中の double の線形補間と球面線形補間
        CheckPoseEqual(actual, expected, /*rotation=*/1e-5, /*translation_m=*/1e-5);  // q と -q は同じとみなす
    }
}

TEST_CASE("loop: t = 1.0 equals t = 0 and t = 1.0 + eps equals t = eps")  // (3)
{
    // len = 1.0（全チャンネルのキーの時刻の最大値）。WrapClipTime(1.0) == 0、WrapClipTime(1.0 + eps) == eps
}

TEST_CASE("without loop the pose stops at len")
{
}

// Scene/HumanoidRetargetTests.cpp（受け入れ条件 (2)。L1）
TEST_CASE("walk applied to the demo character matches the VRM Animation formula in double")
{
    const auto model = SDEngine::Asset::ImportVrm(AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
    const auto clip = SDEngine::Asset::ImportVrma(AssetsPath("Motions/Walk/walk_normal_002.vrma"));
    const double hips_scale = ModelHipsHeight(*model) / VrmaRestHipsHeight(*clip);  // ファイルから計算する（数値を埋め込まない）
    MESSAGE("hips scale: " << hips_scale);
    for (const double t : {0.0, 0.5})
    {
        const auto actual = ApplyWalkWithEngine(*model, *clip, t);       // SampleClip → RetargetHumanoid（float）
        const auto expected = ApplyWalkWithFormula(*model, *clip, t);    // 仕様の式 L · W⁻¹ · N · W（W はボーン自身のレストのワールド回転）を double で
        CheckEachHumanoidBone(actual, expected, /*rotation=*/1e-5);
        CHECK(Distance(actual.hips_position, expected.vrma_hips_position * hips_scale) <= 1e-5);
    }
}

// Scene/AnimatorSystemTests.cpp（L1）
TEST_CASE("Animator moves bones only while playing and keeps the saved pose while stopped")  // Q-ANIM-04
{
}

TEST_CASE("playback position advances by delta x Speed")
{
}

TEST_CASE("the lowest point of the feet at t = 0.5 is recorded")  // (5)。暫定値の記録
{
    // test_animation_pose と同じ配置で t = 0.5 の姿勢を当て、CPU のスキニング（FR-TOON-05 の SkinVerticesOnCpu）で
    // 変形した頂点の最小の y をログに書く（判定はしない。実装で確定すること）
}
```

- 許容値（姿勢の 1e-5）は `Tests/tolerances.json` に名前を付けて足す（FR-TST-05）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| (1) 姿勢が CPU 参照値（double）と一致 | `ClipSamplerTests`: 時刻の並びで、float の実装の結果と double の参照を比べる（q と −q は同じとみなす。L1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行と、`Build/test-log.txt` の最大誤差 |
| (2) 変換式と腰の倍率 | `HumanoidRetargetTests`: 同梱のモデルに歩行を当て、各 Humanoid ボーンの回転と Hips の位置を double の式と比べる（L1） | 同上と、計算した倍率 |
| (3) ループ | `ClipSamplerTests` のループのテスト（L1） | 同上 |
| (4) `test_animation_pose` の画像テスト | ヘッドレス実行（FR-TST-01）で `--animation-time 0.5` を付けて描き、候補（`Tests/Images/test_animation_pose.png`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。`RunTests.bat` の L2 は、マニフェストの項目の `args` にある `--animation-time 0.5` を付ける（決めたこと 3） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| (5) 足の最下点の高さ | 足の最下点のテスト（L1）で、`test_animation_pose` の姿勢の変形後の頂点の最小の y を測り、記録する（暫定値） | `Build/test-log.txt` の値（[実装で確定すること](../../仕様書/実装で確定すること.md) に渡す） |
| （補助）Inspector | `AnimatorInspectorViewModelTests`（L1） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |
| （共通）ヒープ確保 | 再生中の毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations --play` で `test_animation_pose` を回す） | `Build/test-results.txt` |

### 先に要るもの

- アニメーションクリップの読み込み（FR-ANIM-01）、スキニング（glTF の skin 変形）（FR-TOON-05）、ポーズの編集と保存（FR-TOON-06）
- 再生と停止（FR-TIME-02）、経過時間と Time Scale（FR-TIME-03）
- アセット参照フィールドの割り当て（FR-INS-07）

### 実装で確かめること

- VRM Animation の仕様の式の L と W が、どのノードのどの姿勢（ローカルかワールドか、モデルか `.vrma` か）を指すか。仕様の文を読み、式のテスト（受け入れ条件 (2)）の double の側と実装の側を同じ定義で書く。定義が読み取れなければ、実装せずに報告する。
- 腰の高さの比が、2026-11-20 の実測（0.9081 / 0.9399）と同じになること。違えば、どちらの値の取り方が違うかを報告する。
- Mesh Renderer の Materials の欄（FR-INS-07）に、要素の数と「+」「−」がすでにあれば、Clips の欄はそれを使い、Animator 専用の部品を作らない。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_animation_pose` は歩行の t = 0.5 秒にする。ヘッドレス実行（FR-TST-01）に、Animator の再生位置を固定する引数を足す（再生はせず、その時刻の姿勢を 1 回当てて描く）。
2. 再生位置は、型情報に載せない、ランタイム専用の別のコンポーネントに持ち、停止でシーンを送り直すときに消える形にする。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: マニフェスト（`Tests/Images/manifest.json`）の画像の項目に、省略できる 2 つの欄を足す。`args`（文字列の並び。L2 が共通の引数 `--scene <シーン> --frames <N> --compare <その PNG> --debug-layer --gpu-validation` のあとに付ける）と `scene`（描くシーンの名前。省略したときは画像の名前と同じ）。`test_animation_pose` の項目は `"args": ["--animation-time", "0.5"]` を持つ。`ImageManifest`（FR-TST-01）がこの 2 つを読み、マニフェストと画像の 1 対 1 のテストに「`scene` のシーンのファイルがある」ことを足す。シーンのファイルに再生位置を書く案と、`RunTests.bat` にシーンの名前で分ける行を書く案は採らない。理由: 引数の要る画像や、1 つのシーンから描く画像が増えても、マニフェストの項目を足すだけで `RunTests.bat` と Runtime.exe を変えずに済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

4. Runtime.exe の `--play` は、表でいちばん前にそれを使う（動作検証の `--count-allocations --play`）この要件で、起動したら `PlayController::SetState(Playing)` にするだけの最小の形で作る（D-PH-17）。デモ v1（FR-DEMO-01）の決めたこと 8 と、11 の再生中の操作の要件は、これを使う。理由: 使う要件のうち最も前で作れば、あとの要件は前に作られた引数を使うだけになる。
