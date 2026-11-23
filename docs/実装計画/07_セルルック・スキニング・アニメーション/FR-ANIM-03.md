# FR-ANIM-03 アニメーション中のスキニング実行

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、Q-ANIM-05（前フレームの変形後の頂点をモーションベクトルに使う）、D-RND-01 のパス 0（アニメーション中は毎フレーム）とパス 9（MV は前フレームの変形後の頂点から書く）、D-RND-10（アウトラインも MV を書く）、D-ENG-37、D-TST-09、D-TST-11、[coding-style](../../rules/coding-style.md) から作った。名前は FR-TOON-03〜05、FR-ANIM-02 の作業の計画と、「Deferred 描画の骨格」（FR-RND-01）の骨組み（モーションベクトルの形式）に合わせた。

### 受け入れ条件（仕様書のまま）

画像テスト（D-TST-04 の画像テスト行）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Skinning/SkinnedVertexHistory.h/.cpp` | `SDEngine::RenderPipeline::SkinnedVertexHistory` | `SkinnedMeshInstance`（FR-TOON-05）が持つ、変形後の頂点バッファ 2 本。変形したフレームで今と前を入れ替え、前フレームの位置を残す（Q-ANIM-05）。変形しなかったフレームでは、前を今と同じバッファにする（モーションベクトルが 0 になる） |
| RenderPipeline | `RenderPipeline/Skinning/SkinningPass.cpp`（足す） | — | アニメーション中（ポーズの版の番号が毎フレーム進む間）は毎フレーム変形する（D-RND-01 のパス 0）。書き先は `SkinnedVertexHistory` の今のバッファ |
| RenderPipeline | `RenderPipeline/Toon/ToonForwardPass.cpp`、`ToonOutlinePass.cpp`（足す） | — | スキンメッシュでは、前フレームの変形後の頂点（`SkinnedVertexHistory` の前のバッファ）と前フレームのワールド行列から前の位置を求め、GBuffer と同じ形式のモーションベクトルを書く（D-RND-01 のパス 9。アウトラインのパス 10 も同じ。D-RND-10） |
| RenderPipeline | `RenderPipeline/Passes/DepthPrepass.cpp` ほか、変形後の頂点を読むパス（足す） | — | 今のバッファを読む（入れ替えのあとの番号で引く） |
| Scene | `Scene/SkinningPoseSystem.cpp`（足す） | — | Animator（FR-ANIM-02）がボーンを動かしたフレームでは、ボーンの `LocalToWorld` が変わるので、毎フレーム変形を求める（足すのは、これが成り立つことのテスト） |
| シェーダ | `Runtime/Shaders/MToon.hlsl`、`Runtime/Shaders/MToonOutline.hlsl`（足す） | — | 前フレームの位置を頂点バッファの番号（bindless）で読んでモーションベクトルを出す。アウトラインは、前フレームの変形後の頂点を前フレームの法線方向に膨らませた位置を前の位置にする |
| Runtime.exe | `Runtime/Runtime/CommandLine.h/.cpp`、`main.cpp`（足す） | `--fixed-delta <秒>`、`--capture-texture <リソース名>` | この要件で足す（決めたこと 3、4）。`--fixed-delta`: 毎フレームの経過時間をその秒数に固定する（Animator、Time Of Day、自動露出の近づけが同じ値を読む）。`--animation-time` と一緒に渡したときの意味は決めたこと 3。`--capture-texture`: `--capture` で書く画像を、出力の代わりに名前で選んだ RenderGraph のリソースにする（`MotionVectors` の写し方は決めたこと 3）。数でない値と、知らないリソース名は終了コード 2（D-ENG-57）。あとのデモ v1（FR-DEMO-01）、Exposure（FR-PP-03）、Motion Blur（FR-PP-05）もこの 2 つを使う |
| テスト | `Tests/Runtime.Tests/Runtime/CommandLineTests.cpp`（無ければ作る。足す） | — | `--fixed-delta` と `--capture-texture` の読み取りと、誤った値で終了コード 2 になること |
| テスト | `Tests/Runtime.Tests/RenderPipeline/SkinnedVertexHistoryTests.cpp` | — | 下のテストコード 1、2（doctest の GPU のテスト。D-TST-11） |
| テスト | `Tests/Runtime.Tests/Scene/SkinningPoseSystemTests.cpp`（FR-TOON-05 で作ったものに足す） | — | 下のテストコード 3 |

- モーションベクトルを使う TAA と Motion Blur は「TAA と画面空間エフェクト」で作る（要件の本文）。この要件では、前フレームの頂点を持ち、モーションベクトルを書くところまでを「検証済み」の対象にする（決めたことの 2）。
- 静止中（ポーズが変わらないとき）は、スキニング（FR-TOON-05）のとおり変形しない。そのときの前フレームの位置は今の位置と同じにし、モーションベクトルは 0 になる。
- 変形後の頂点バッファを 2 本持つので、スキンメッシュ 1 つあたりの GPU メモリが 1 本ぶん増える。毎フレームの確保はしない（D-ENG-37。2 本とも作るときに確保する）。

### 手順

1. `SkinnedVertexHistory` と、テスト 1、2 を先に書き、失敗を確かめる。
2. `SkinningPass` の書き先を `SkinnedVertexHistory` にし、テスト 1、2 を通す。
3. `ToonForwardPass`、`ToonOutlinePass` とシェーダに、前フレームの位置からのモーションベクトルを足す。
4. テスト 3 を足して通す。
5. Runtime.exe に `--fixed-delta` と `--capture-texture` を足し、`CommandLineTests` を通す（決めたこと 3、4）。足した引数の名前を 40_検証 の起動の引数の注に足すよう、進める役に報告する。画像テストを作る（2 つの続いた時刻の描き方と Motion Vectors の書き出しは決めたこと 3）。候補を作る（承認待ち）。
6. `test_animation_pose`（FR-ANIM-02）の Scene Color の候補が変わらないこと（差が 0）を確かめる。
7. `RunTests.bat` を回す。

### テストコード

```cpp
// RenderPipeline/SkinnedVertexHistoryTests.cpp（doctest の GPU のテスト。D-TST-11）
TEST_CASE("after two skinned frames the previous buffer holds the first pose")
{
    // 同梱のモデルで、ポーズ A を変形 → ポーズ B を変形。前のバッファを読み戻すと、
    // ポーズ A の CPU 参照（SkinVerticesOnCpu）と 1e-4 m 以内（FR-TOON-05 と同じ許容値）。今のバッファはポーズ B と一致
    CHECK((*device)->GetDebugMessageCount() == 0);
}

TEST_CASE("when the pose does not change the previous position equals the current one")
{
    // ポーズ A を変形したあと、変えずに 1 フレーム。前と今の位置が一致する（モーションベクトルが 0）
}

// Scene/SkinningPoseSystemTests.cpp（L1）
TEST_CASE("while an Animator plays, the pose version advances every frame")
{
    // Animator（FR-ANIM-02）を付けて再生中のフレームを 3 回回すと、ポーズの版の番号が毎フレーム進む。停止中は進まない
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 画像テスト | ヘッドレス実行（FR-TST-01）で、`test_animation_pose` の配置を歩行の t = 0.5 秒と、その 1 フレーム後の 2 つの続いた時刻で描き（`--animation-time`。FR-ANIM-02）、2 枚目の Scene Color と Motion Vectors の両方を候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。描き方は決めたこと 3（`--frames 2 --fixed-delta` と `--capture-texture MotionVectors`。マニフェストの `args` に書く。FR-ANIM-02 の決めたこと 3） | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
| （補助）前フレームの頂点 | `SkinnedVertexHistoryTests.cpp`（doctest の GPU のテスト） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行 |
| （補助）前の候補を変えない | `test_animation_pose` の Scene Color の候補との差が 0（D-TST-12 の (1)。モーションベクトルを足しても Scene Color は変わらない） | `Build/test-results.txt` の L2 の行 |
| （共通）Debug Layer、ヒープ確保 | エラーと警告が 0（NFR-02）。毎フレームのヒープ確保 0（NFR-11。`Runtime.exe --count-allocations --play` で `test_animation_pose` を回す） | `Build/test-log.txt`、`Build/test-results.txt` |

### 先に要るもの

- Animator コンポーネントとボーン更新（FR-ANIM-02）、スキニング（glTF の skin 変形）（FR-TOON-05）
- トゥーンの描画経路とアルファ（FR-TOON-03。パス 9 のモーションベクトル）、トゥーンのアウトライン（FR-TOON-04。パス 10）
- Deferred 描画の骨格（FR-RND-01。モーションベクトルの形式）

### 実装で確かめること

- 前フレームのワールド行列（`FrameConstants` の前フレームの行列。FR-RND-01）と、前フレームの変形後の頂点を組み合わせたときに、静止したキャラクターの Motion Vectors が全画素 0 になること。
- 影（Shadow Map）のパスは、モーションベクトルを書かないので今のバッファだけを読むこと。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 画像テストは、`test_animation_pose` の配置で、歩行の 2 つの続いた時刻（t = 0.5 秒と、その 1 フレーム後）を描き、2 枚目の Scene Color と Motion Vectors の両方を候補として保存する（MV の画像は、TAA の前に動きを確かめる手段になる）。
2. まとまりのファイルの補足「一部は TAA と画面空間エフェクトのときに作る」は、TAA と Motion Blur がモーションベクトルを使う部分だけと読む。この要件では、モーションベクトルを書くところまでを「検証済み」の対象にする。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

3. 自己解決（D-PH-31）: `--animation-time <秒>` を `--frames <N>` と `--fixed-delta <秒>`（この要件で足す。決めたこと 4）と一緒に渡したときは、「1 フレーム目をその時刻の姿勢にし、2 フレーム目からは固定の経過時間で Animator を進める」と定める（`--frames 1` のときは今の意味と同じ）。この要件の画像は `--animation-time 0.5 --frames 2 --fixed-delta 0.0166667`。Motion Vectors の画像は、書き出す RenderGraph のリソースを名前で選ぶ汎用の引数 `--capture-texture <リソース名>`（既定は出力。`MotionVectors` を選ぶと、モーションベクトルの値 (x, y)（UV の単位。今のフレームの位置 − 前のフレームの位置。FR-RND-01）を R = 0.5 + 32x、G = 0.5 + 32y、B = 0 に写して 0〜1 に切る。倍率 32 は `kMotionVectorCaptureScale` の 1 か所に置く）で書き出す。Scene Color の画像と Motion Vectors の画像は、同じシーン `test_animation_pose` の 2 つのマニフェストの項目（`test_animation_pose_next`、`test_animation_pose_motion_vectors`。`scene` と `args` を持つ）にする。2 つの引数の名前は、作るときに 40_検証 の起動の引数の注に足す。理由: デバッグ表示の有無に頼らずにどのリソースでも画像にでき、GBuffer や AO の画像を足すときも同じ引数で済む。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

4. `--fixed-delta <秒>` と `--capture-texture <リソース名>` は、この要件で Runtime.exe に足す。実装計画の表で前にある要件で作る形にする（D-PH-17）。デモ v1（FR-DEMO-01）は、この要件で足した `--fixed-delta` を使い、`--day-length` と `--frame-stats` だけを足す（FR-DEMO-01 の作るファイルの表と決めたこと 1、8 は、この形になっている。`--play` は Animator コンポーネントとボーン更新（FR-ANIM-02）で作る）。Exposure（FR-PP-03）の決めたこと 9 と Motion Blur（FR-PP-05）の決めたこと 1 も、この要件の `--fixed-delta` を使う。`--fixed-delta` を `--animation-time` なしで渡したときは、毎フレームの経過時間をその値に固定するだけにする（FR-DEMO-01 の通し再生の意味）。決めたこと 3 の「FR-DEMO-01 の引数」は、互いに相手の要件で作ると読める古い書き方なので直した。`MotionVectors` の写し方の x、y は UV の単位（FR-RND-01 のモーションベクトルの形式）と書き直した（40_検証 の起動の引数の注の書き方も同じ直しが要るので、進める役に報告する）。理由: 使う要件のうち最も前のこの要件で作れば、どの要件も前に作られた引数を使うだけになり、引数の意味が 1 か所で決まる。
