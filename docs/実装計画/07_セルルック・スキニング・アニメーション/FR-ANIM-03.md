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
5. 画像テストを作る（2 つの続いた時刻を描く方法は確認したいことの 1）。候補を作る（承認待ち）。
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
| 画像テスト | ヘッドレス実行（FR-TST-01）で、`test_animation_pose` の配置を歩行の t = 0.5 秒と、その 1 フレーム後の 2 つの続いた時刻で描き（`--animation-time`。FR-ANIM-02）、2 枚目の Scene Color と Motion Vectors の両方を候補（`Tests/Images/`）と比べる（D-TST-04 の画像テスト行。承認前は候補との差。U-03-4）。描き方は確認したいことの 1 | `Build/test-results.txt` の L2 の行、`Tests/Images/manifest.json` の候補の行 |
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

### 確認したいこと

1. 2 つの続いた時刻を描き、2 枚目の Motion Vectors を画像として比べる方法が決まっていない。`--animation-time` は「再生はせず、その時刻の姿勢を 1 回当てて描く」（[40_検証](../../仕様書/品質/40_検証.md) の引数の一覧）ので、1 回の実行で 2 つの時刻を描けない。また、出力の画像は最後のフレームの出力（Scene Color をトーンマップしたもの）で、Motion Vectors を選んで書き出す引数が無い（同じ一覧に無い）。案: (a) `--animation-time` を、`--frames 2` と `--fixed-delta`（FR-DEMO-01 の引数）と一緒に渡したときは「1 フレーム目をその時刻にし、以後は固定の経過時間で進める」と定め、Motion Vectors はトゥーン用デバッグパネル（FR-DBG-09）や Post / TAA のパネルと同じデバッグ表示を選ぶ引数で書き出す、(b) Motion Vectors を読み戻して値で判定する doctest の GPU のテスト（D-TST-11）に替え、画像は Scene Color だけを比べる。おすすめは (a)（決めたことの 1 のまま、引数の意味を足すだけ。引数は 40_検証 の注に足す）。MToon のシェーディング（FR-TOON-02）の確認したいことの 1、トゥーン用デバッグパネル（FR-DBG-09）の確認したいことの 1 と一緒に決める。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 画像テストは、`test_animation_pose` の配置で、歩行の 2 つの続いた時刻（t = 0.5 秒と、その 1 フレーム後）を描き、2 枚目の Scene Color と Motion Vectors の両方を候補として保存する（MV の画像は、TAA の前に動きを確かめる手段になる）。
2. まとまりのファイルの補足「一部は TAA と画面空間エフェクトのときに作る」は、TAA と Motion Blur がモーションベクトルを使う部分だけと読む。この要件では、モーションベクトルを書くところまでを「検証済み」の対象にする。
