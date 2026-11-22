# FR-SV-03 Scene View のカメラ操作

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05 の操作の表、3.4 節の「カメラ速度の変え方」）、D-CNV-01（左手系・Y-up・メートル）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（Scene View のカメラはランタイムが持ち、`ViewCamera` でエディタが記録する。`FocusSelection`）、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5 から作った。入力は FR-EDT-07 の `Core/Input`、子ウィンドウは FR-SV-01 のものを使う。

### 受け入れ条件（仕様書のまま）

1. 統合テスト: ヘッドレスのランタイムに入力メッセージ（右ドラッグ、Alt+左ドラッグ、中ボタン、ホイール、WASD / Q / E、F）を送り、問い合わせで返るカメラの位置と向きが、CPU で計算した期待値と 1e-4 以内。
2. カメラ速度を変えると、移動量が速度に比例する。
3. F で、注視点が選択物の AABB の中心になる。
4. UI 自動化: Scene View の子ウィンドウへ実際のマウス入力を送り、カメラが期待する向きに動く（符号）。別プロセスの子ウィンドウへ送れなければ、統合テストだけで判定し、送れなかった事実を記録して、実機の操作は最後の人の確認（L3）で見る。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Runtime.exe | `EditorView/SceneCameraController.h/.cpp`（置き場所は FR-EDT-07 の「確認したいこと」の 5） | `SceneCameraController` | 注視点、向き（ヨーとピッチ）、距離、速度を持つ。`HandleInput(const InputEvent&)` と `Update(delta_seconds)`。右ドラッグ中は WASD で前後左右、Q / E で下 / 上、マウスで見回す。Alt＋左ドラッグで注視点を中心に回る。中ボタンでパン。ホイールでズーム。右ドラッグ中のホイールで速度を変える（3.4 節）。式と定数は「確認したいこと」の 1 |
| Runtime.exe | `EditorView/SceneCameraController.cpp` | `FocusOn(const Aabb&)` | `FocusSelection` を受けたら、選択物の AABB の中心を注視点にする。AABB の出どころは「確認したいこと」の 2 |
| Runtime.exe | `EditorView/ViewHost.cpp`（変える） | — | カメラが動いているあいだ `ViewCamera`（注視点、向き、距離）を 10 Hz まで送り、止まったら最後の値を送る（C §3 の一覧の間引き）。描画のビューと射影の行列をカメラから作る |
| Core | `Core/Math.h`（変える） | `SDEngine::Float3`、`Quaternion`、`Float4x4` | FR-ECS-02 で作る数学の型を使う。足りない関数（ヨーとピッチからの回転、ビューと射影の行列、`Aabb`）を足す |
| Editor.Core | `SceneView/SceneViewToolbarViewModel.cs` | `SDEngine.Editor.Core.SceneView.SceneViewToolbarViewModel` | カメラ設定の速度の数値欄（3.4 節）。変えたらランタイムへ送り、ランタイムで変わった値を受けて表示を直す。メッセージの項目は「確認したいこと」の 3 |
| Editor.Core | `SceneView/SceneViewViewModel.cs`（変える） | `LastCamera` | `ViewCamera` を記録する（停止中のメニューからの作成の注視点。21 3.4 節） |
| Editor | `Panels/SceneViewToolbar.xaml` | カメラ設定 | Scene View のツールバーに、速度の数値欄を出すカメラ設定を置く |

- カメラの毎フレームの処理（`Update`、行列の計算）は、定常状態でヒープを確保しない（D-ENG-37）。
- 角度はデータと表示では度、内部の計算ではラジアン（02_規約 §3.1）。

### 手順

1. `SceneCameraController` の C++ の単体テスト（下の 1〜3）を先に書く。期待値は、テストの中に別に書いた CPU の参照の式で出す（同じ関数を呼ばない）。
2. `SceneCameraController` を作り、`ViewHost` につないで描画の行列に使う。
3. `ViewCamera` の送信と、エディタの `LastCamera`、ツールバーの速度の数値欄を作る（下の 4）。
4. 統合テスト（下の 5）。入力の送り方は FR-EDT-07 の「確認したいこと」の 3、カメラの読み方は「確認したいこと」の 4。
5. UI 自動化（下の 6）。子ウィンドウにマウス入力を送れたかを記録する。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// Tests/Runtime.Tests/EditorView/SceneCameraControllerTests.cpp
TEST_CASE("Alt + left drag orbits around the pivot")  // 1
{
    SceneCameraController camera(TestCameras::LookingAtOriginFrom({0, 0, -10}));
    camera.HandleInput(KeyDown(VK_MENU));
    camera.HandleInput(MouseDown(MouseButton::Left, {100, 100}));
    camera.HandleInput(MouseMove({140, 100}));
    const CameraPose expected = Reference::Orbit(TestCameras::LookingAtOriginFrom({0, 0, -10}), {40, 0});
    CHECK(Distance(camera.GetPosition(), expected.position) <= 1e-4f);
    CHECK(AngleBetween(camera.GetForward(), expected.forward) <= 1e-4f);
}

TEST_CASE("movement during a right drag is proportional to the camera speed")  // 2
{
    const float moved_1 = MoveForwardFor(1.0f, /*speed*/ 1.0f);
    const float moved_2 = MoveForwardFor(1.0f, /*speed*/ 2.0f);
    CHECK(std::abs(moved_2 - 2.0f * moved_1) <= 1e-4f);
}

TEST_CASE("F moves the pivot to the center of the selection AABB")  // 3
{
    SceneCameraController camera(TestCameras::Default());
    camera.FocusOn({.min = {1, 2, 3}, .max = {3, 4, 5}});
    CHECK(Distance(camera.GetPivot(), {2, 3, 4}) <= 1e-4f);
}
```

```csharp
// 4. Tests/Editor.Tests/SceneView/SceneViewToolbarViewModelTests.cs
[Fact]
public void SpeedChangedInTheRuntimeIsShownInTheToolbar() { /* 速度を載せた ViewCamera を受ける → 数値欄の値が変わる */ }

// 5. 統合テスト（受け入れ条件 1〜3）: 右ドラッグ、Alt+左ドラッグ、中ボタン、ホイール、WASD / Q / E、F の台本を送り、
//    止まったあとのカメラの位置と向きが、テストの中の CPU の式の値と 1e-4 以内。F の前に 1 つのエンティティを選んでおく。
// 6. Tests/Editor.UiTests/SceneCameraUiTests.cs（受け入れ条件 4）: 子ウィンドウの上で右ボタンを押したまま右へ動かす → カメラのヨーが増える（符号だけを見る）。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 入力ごとの位置と向きが 1e-4 以内 | `SceneCameraControllerTests` と統合テスト | `Build/test-log.txt` |
| 2. 移動量が速度に比例 | 同上 | `Build/test-log.txt` |
| 3. F で AABB の中心 | 同上（AABB の出どころは「確認したいこと」の 2） | `Build/test-log.txt` |
| 4. 実際のマウスで向き（符号） | `SceneCameraUiTests`。送れなければ記録して、統合テストだけで判定し、実機は最後の人の確認（L3） | `Build/test-log.txt`、記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- FlaUI のマウス入力（`SendInput`）が、別プロセスの子ウィンドウに届くか（[実装で確定すること](../../仕様書/実装で確定すること.md) §2.1 の 5）。
- 右ドラッグ中にマウスが子ウィンドウの外へ出ても操作が続くよう、ランタイムがマウスをキャプチャできるか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **カメラ操作の式と定数。** 受け入れ条件は「CPU で計算した期待値」と比べるが、式（1 画素あたりの回転の角度、パンの量、ホイール 1 目盛りのズームの倍率、既定の速度、ホイールでの速度の変え方と範囲）が決まっていない。おすすめ: Unity の操作感に近い値を暫定値（案）として決めて進め、測った値と使い心地を記録して、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md) に足す）。
2. **F の AABB の出どころ（順番の食い違いを含む）。** 描画するもの（メッシュ）の取り出しは FR-ECS-04（05）で、03 のエンティティにはメッシュの境界が無い。おすすめ: メッシュを持たないエンティティは、位置を中心にした 1 m の立方体を AABB にする。メッシュの境界は FR-ECS-04 のときに足す。複数選択は、全員の AABB を合わせた箱。
3. **カメラ速度のメッセージの項目。** `SetViewOptions` と `ViewCamera`（C §3 の一覧）に速度の項目が無い。おすすめ: `SetViewOptions` に `cameraSpeed` を、`ViewCamera` に `speed` を足す（右ドラッグ中のホイールでランタイムが変えた値をエディタに返すため）。
4. **統合テストでのカメラの読み方。** 受け入れ条件は「問い合わせで返る」と書くが、一覧にカメラの問い合わせは無い。おすすめ: 止まったときに送られる `ViewCamera` の最後の値で比べる。UI 自動化からは、FR-SV-01 の「確認したいこと」の 4 と同じ方法（入れ物の `ItemStatus`）で読む。
