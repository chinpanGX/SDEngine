# FR-TOD-03 太陽の向きへの空・影・環境光の追従

| 項目 | 内容 |
|---|---|
| まとまり | [08 空・時刻・SH9](../08_空・時刻・SH9.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2、Q-TOD-03、Q-TOD-04、Q-TOD-07、D-TOD-03、D-TOD-04）、[12_描画](../../仕様書/描画/12_描画.md)（D-RND-06）、[40_検証](../../仕様書/品質/40_検証.md) §3.8 と許容値の表、決定記録（D-TST-09、D-ENG-59、D-EDT-16、D-PH-23 の (2)）、[coding-style](../../rules/coding-style.md) から作った。名前は、このまとまりの「大気散乱の空と環境光」（FR-RND-05）、「Lighting ウィンドウの Environment」（FR-LGT-01）、「時刻による太陽の向きの決定」（FR-TOD-02）と、06 の影（`CascadedShadowSetup`、`ShadowMapPass`）に合わせた。

### 受け入れ条件（仕様書のまま）

1. 時刻 4 パターンの画像テスト（`test_time_of_day`。時刻は固定。Q-TOD-07）。
2. 時刻は 0.0 / 0.27 / 0.5 / 0.73（真夜中、日の出の直後、南中、日の入りの直前。0.27 と 0.73 の太陽高度は約 5.9°。D-TOD-07）。
3. 画像テストの許容値は D-TST-04。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `RenderPipeline/Sky/SunState.h/.cpp` | `SDEngine::RenderPipeline::SunState` | 太陽の向きと照度。`Update(const RenderScene&)` で前のフレームと比べ、動いたか（`HasMoved()`）を返す。環境キューブを作り直す契機にする（D-RND-06）。動いたとみなす差は決めたこと 6 |
| RenderPipeline（変更） | `RenderPipeline/Sky/EnvironmentCube.h/.cpp`（FR-RND-05） | `EnvironmentCube` | 太陽が動き続けるときは、作り直しを数フレームに分け、1 フレームに 1 面ずつ（6 フレームで 1 周）更新する（Q-TOD-03）。1 フレームの面の数は `EnvironmentCubeSettings::faces_per_frame`（既定 1）の 1 か所に置く。作りかけの面は別のキューブに書き、6 面がそろったら入れ替えて、鏡面プリフィルタと SH9 を作り直す（作りかけの面を描画に使わない）。止まっていたあとの最初の変化と、シーンを読んだ最初のフレームは、6 面を 1 フレームで作る（決めたこと 7） |
| RenderPipeline（変更） | 空の LUT のパス（FR-RND-05 の `AtmosphereLutPasses`） | — | 空の LUT は毎フレーム、今の太陽の向きで更新する（Q-TOD-03）。FR-RND-05 で毎フレームにしてあることを確かめる |
| RenderPipeline（変更） | 影（FR-RND-04 の `CascadedShadowSetup`、`ShadowMapPass`） | — | CSM が `RenderScene` の太陽の向きに毎フレーム追従することを確かめる。太陽が地平線の下のときは、透過率が 0 になったライトの影を描かない（決めたこと 5） |
| Runtime.exe（変更） | `Runtime/Runtime/RenderExtractSystem.cpp`（FR-ECS-04） | — | 空・影・環境光の太陽は、Lighting の Sun Source のライト（空なら最も明るい Directional Light。`ResolveSunLight`）。Time Of Day が回したライトがそれと同じなら、時刻に追従する（D-TOD-04）。`TimeOfDaySystem`（Simulation）のあとの Presentation の段階なので、同じフレームの向きが入る |
| Scene | `Scene/Lighting/SunLight.h/.cpp`（変更） | `SDEngine::Scene::CheckSunSourceMismatch` | Lighting の Sun Source（`ResolveSunLight` の結果）と、使われている Time Of Day（Hierarchy の順で最初の 1 つ）の Sun Source が別のライトを指すときに、Console に警告を 1 回出す（D-TOD-04）。同じ状態が続くあいだは繰り返さない。`TimeOfDaySystem` から毎フレーム呼ぶ。ヒープを確保しない |
| Tests | `Tests/Runtime.Tests/Scene/SunLightTests.cpp`（変更） | — | 2 つが別のライトを指すときに警告が 1 回だけ出る。同じライトのとき、Time Of Day が無いときは出ない（CPU） |
| Tests | `Tests/Runtime.Tests/RenderPipeline/EnvironmentCubeScheduleTests.cpp` | — | 太陽が毎フレーム動くとき、1 フレームに更新する面が 1 つで、6 フレームで 6 面がそろって入れ替わること。止まっていれば作り直さないこと（CPU。面の選び方だけを見る） |
| テストシーン | `Tests/Scenes/test_time_of_day_000.scene`、`_027`、`_050`、`_073`（D-TST-09、D-ENG-59。時刻を 0.27 / 0.73 にしたので、`_025`、`_075` から名前を替えた。D-TOD-07） | — | 受け入れ条件 1、2。`test_sky` と同じ地面とカメラに、影が見える箱を 1 つ足し、Time Of Day の時刻だけを替える（0.0、0.27、0.5、0.73。Orbit Tilt は既定の 35）。Time Of Day の Sun Source と Lighting の Sun Source は同じ Directional Light を指す。4 パターンはシーンファイルを分けて与える（ヘッドレス実行の CLI を広げない）。時刻は固定し、再生しない（Q-TOD-07）。候補画像は `Tests/Images/test_time_of_day_000.png` などで、`manifest.json` に `approved: false` で載せる |

### 手順

0. 前の要件の形を確かめる: `EnvironmentCube` が 6 面を 1 フレームで作る形（FR-RND-05）、`RenderScene` の太陽、`CascadedShadowSetup` がライトの向きを毎フレーム受けるか（FR-RND-04）、ヘッドレス実行（FR-TST-01）で停止中のシステム（`SystemRunMode::Always`）が回るか。
1. `CheckSunSourceMismatch` を作る。テストを先に書く（下の 1）。
2. `SunState` と、`EnvironmentCube` の面を分けた更新を作る。テストを先に書く（下の 2）。
3. 4 つのテストシーンを作り、`Runtime.exe --scene test_time_of_day_050 --frames N --capture` で描いて、空・影・環境光が太陽に合っていることを出力画像で見る。候補画像を作って `manifest.json` に `approved: false` で足す。40_検証 §3.8 の `test_time_of_day` の行と中身が合っていることを確かめる。
4. 真夜中（0.0）の画像と、そのときの SH9 の L0 の係数（環境光の値）をログに出して記録する（D-PH-23 の (2)）。
5. 時刻を毎フレーム進めたときの、環境キューブのパスの GPU 時間を Rendering Debugger のパスごとの時間（FR-DBG-03）で見て記録する。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/SunLightTests.cpp（足す）
TEST_CASE("a mismatch between the lighting sun source and the time of day sun source is warned once")
{
    SDEngine::Scene::Scene scene;
    const auto lighting_sun = AddLight(scene, LightType::Directional, 1.0f);
    const auto rotated_sun = AddLight(scene, LightType::Directional, 1.0f);
    scene.GetRenderSettings().sun = lighting_sun;
    AddTimeOfDay(scene, {.sun_source = rotated_sun});
    CapturedLog log;                                   // ログの受け口をテストで差し替える
    SunSourceMismatchState state;
    for (int frame = 0; frame < 3; ++frame)
    {
        SDEngine::Scene::CheckSunSourceMismatch(scene, state);
    }
    CHECK(log.CountWarnings() == 1);
    scene.GetRenderSettings().sun = rotated_sun;       // 直したら出ない。もう一度ずらすとまた 1 回出る
    SDEngine::Scene::CheckSunSourceMismatch(scene, state);
    CHECK(log.CountWarnings() == 1);
}

// Tests/Runtime.Tests/RenderPipeline/EnvironmentCubeScheduleTests.cpp
TEST_CASE("a moving sun refreshes one cube face per frame and swaps after six frames")
{
    EnvironmentCubeSchedule schedule({.faces_per_frame = 1});
    std::vector<uint32_t> updated_faces;
    for (int frame = 0; frame < 6; ++frame)
    {
        const auto step = schedule.Advance(/*sun_moved=*/true);
        REQUIRE(step.faces.size() == 1);
        updated_faces.push_back(step.faces[0]);
        CHECK(step.swap == (frame == 5));
    }
    std::ranges::sort(updated_faces);
    CHECK(updated_faces == std::vector<uint32_t>{0, 1, 2, 3, 4, 5});
    CHECK(schedule.Advance(/*sun_moved=*/false).faces.empty());   // 止まって 1 周そろえば作り直さない
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- 面の選び方（`EnvironmentCubeSchedule`）は GPU を使わない小さなクラスに分けて、CPU で確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1〜3. 時刻 4 パターンの画像テスト | `RunTests.bat` の L2 で、ヘッドレス実行（FR-TST-01）が 4 つのシーンを `--compare Tests/Images/test_time_of_day_<時刻>.png --debug-layer --gpu-validation` で描き、候補と比べる（D-TST-04 の画像テストの行。承認前は候補との差。U-03-4）。画像は、環境キューブの全面がそろってから撮る（`--frames` で 6 フレーム以上。D-EDT-16） | `Build/test-results.txt` の L2 の 4 行、`Tests/Images/manifest.json` の候補 |
| （関連）Sun Source の食い違いの警告 | `SunLightTests`（doctest） | `Build/test-log.txt` の doctest の結果 |
| （関連）面を分けた更新の順 | `EnvironmentCubeScheduleTests`（doctest） | 同上 |
| （関連）夜の環境光 | 真夜中（0.0）の画像と、SH9 の環境光の値を記録する。最後の人の確認（[99](../99_人の確認.md)）で決める（D-PH-23 の (2)） | `Build/test-log.txt` の記録、`test_time_of_day_000` の出力画像 |
| （関連）面を分けた更新の時間 | 時刻を毎フレーム進めたとき、環境キューブのパスの GPU 時間を、Rendering Debugger のパスごとの GPU 時間（FR-DBG-03）で見て記録する（合否には入れない） | `Build/test-log.txt` の記録 |
| （規約）Debug Layer 0（NFR-02）、毎フレームのヒープ確保 0（NFR-11）、自分のコードの警告 0 | `RunTests.bat` | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 時刻を進めて空、影、環境光が追従する様子は、エディタで再生して手で確かめ、スクリーンショットを残す（L3 の代わりにはしない）。

### 先に要るもの

- 大気散乱の空と環境光（FR-RND-05）、影（CSM・シャドウアトラス）（FR-RND-04）
- Lighting ウィンドウの Environment（FR-LGT-01。Lighting の Sun Source）
- Time Of Day コンポーネント（FR-TOD-01）、時刻による太陽の向きの決定（FR-TOD-02）
- ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）
- ヘッドレス実行と画像比較 CLI（FR-TST-01）、テストシーンの一覧（FR-TST-04）

### 実装で確かめること

- ヘッドレス実行で、シーンを読んだ最初のフレームの太陽は「動いた」とみなされ、面を分けると 6 フレームかかる。`--frames` の値は、全面がそろって入れ替わったあとのフレームを撮れる数にする（`RunTests.bat` の行に書く）。
- 1 フレームに 1 面の更新のパスの GPU 時間を見て、面の数を変えるかを決めるのは、記録を見たあと（決めたことの 2）。変えたら `faces_per_frame` の既定値だけを変える。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `test_time_of_day` の中身: `test_sky` と同じ地面とカメラに、影が見える箱を 1 つ足し、Time Of Day の時刻だけを替える。4 パターンはシーンファイルを分けて与える。40_検証 §3.8 に書く（仕様書の変更）。
2. 1 フレームに更新する面は 1 面（6 フレームで 1 周）から始め、パスの GPU 時間を見て変える。
3. 空・影・環境光は Lighting の Sun Source のライトを使い、Time Of Day の Sun Source と別のライトを指すときは Console に警告を 1 回出す（D-TOD-04）。
4. 夜の「弱い環境光」（Q-TOD-04）は、特別な仕組みを足さず大気散乱の結果のままにする。真夜中（0.0）の画像と環境光の値を記録し、最後の人の確認（[99](../99_人の確認.md)）で決める（D-PH-23。2026-11-22、利用者の決定）。

### 決めたこと（2026-11-23。確認したいことへの答え。D-PH-31）

5. 自己解決（D-PH-31）: HDRP と同じく、Physically Based Sky があるときは、Directional Light の色に、カメラの位置での大気の透過率（Transmittance LUT を太陽の向きで引いた値）を掛ける。地平線の下では透過率が 0 になり、光は届かず、そのライトの影も描かない（`ShadowMapPass` は透過率が 0 のライトを飛ばす）。掛ける処理は `SunTransmittance()` の 1 か所に置き、Physically Based Sky が無いときは 1 を返す。真夜中（0.0）の画像と環境光の値は、決めたこと 4 のとおり記録し、最後の人の確認で見る。理由: 夜に地面の下から照らすことが無くなり、夕方の太陽の色も大気から自然に付き、掛け方を変えるときも 1 つの関数で済む。
6. 自己解決（D-PH-31）: 太陽が動いたとみなすのは、前のフレームと比べて、向きのなす角が 0.01° 以上のとき、または照度か色（各成分）が相対で 1e-4 以上変わったとき。2 つのしきい値は `SunState` の定数（`kMovedAngleDeg`、`kMovedRelativeIntensity`）の 1 か所に置く。理由: 浮動小数の誤差で毎フレーム作り直さず、値を変えるときも定数を変えるだけで済む。
7. 自己解決（D-PH-31）: 面を分けるのは、太陽が続けて動いているときだけにする。前のフレームで止まっていたときの最初の変化（停止中にスライダーで時刻を変えた最初のフレーム）と、シーンを読んだ最初のフレームは、6 面を 1 フレームで作り、プリフィルタと SH9 も同じフレームで作り直す。判定は `EnvironmentCube` の `RebuildMode`（`Split` / `Full`）を返す 1 つの関数に置く。理由: 停止中に時刻を動かすと空と影がすぐ変わる（S-16）ことを守り、動き続けるときの負荷は Q-TOD-03 のとおり分けられる。
