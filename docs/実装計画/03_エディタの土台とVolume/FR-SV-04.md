# FR-SV-04 クリック選択（ID バッファ）

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05、前後の関係の注）、Q-PLC-01（ピッキングと同じ GPU の読み戻し、1 フレーム遅れてよい）、U-04（GUID と EnTT の entity の対応表）、U-12（ランタイムが止まっている間はピッキングを無効にする）、D-SCOPE-11（矩形選択は作らない）、D-RND-10 の (3)（ID バッファは `R32_UINT`、0 は無し、Editor Overlay の前、RenderPipeline、エディタで表示しているときだけ）、D-EDT-16（イベント `Picked{viewId, guid, ctrl, shift}`）、D-TST-10、D-ENG-52、D-ENG-59（テストシーンのファイル）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（`PickAt` の問い合わせ、期限 1 秒）から作った。選択の入れ物は `SelectionService`（FR-INS-01 で作る最小の形。FR-EDT-10 が広げる。D-PH-17）、描くものは FR-ECS-04 の `RenderScene`、アイコンは FR-SV-02 の `IconRenderer`、読み戻しは FR-RHI-01 の `ReadbackBuffer`（どれも表で前にある）。

ビューポート内の表示（FR-SV-02）が表で前にあるので、アイコンをクリックで選ぶ部分もこの要件で作る（仕様書の前後の関係の注）。

### 受け入れ条件（仕様書のまま）

1. 指定した画素で期待するエンティティが選ばれるテスト（届いた `Picked` の `guid`、`ctrl`、`shift` で確かめる）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `EditorPasses/IdBufferPass.h/.cpp` | `SDEngine::RenderPipeline::IdBufferPass` | `R32_UINT`（0 は無し、1 からエンティティの番号）と深度を持つパス。パス表の Editor Overlay（16）の前に置き、エディタで表示しているときだけ動く（D-RND-10）。`RenderScene` の描画項目（メッシュ、ワールド行列、エンティティの番号）と、アイコンの四角（FR-SV-02 の `IconRenderer` と同じ位置と大きさ）に番号を書く。深度で手前のものが残る |
| RenderPipeline | `EditorPasses/PickReadback.h/.cpp` | `PickReadback` | 頼まれた画素の 1 つを `ReadbackBuffer` で読み戻す。結果は次のフレーム以降に受け取る（Q-PLC-01）。同じ種類の未処理の頼みは、古いほうを捨てて最新だけ残す（C §3 の一覧の `PickAt` の注） |
| EditorLink | `Runtime/EditorLink/Picking.h/.cpp` | `SDEngine::EditorLink::Picking` | 子ウィンドウの左クリック（ギズモの上でないとき）を受けたら、修飾キーを覚えて読み戻しを頼み、番号を GUID の対応表（U-04）で GUID に直してイベント `Picked{viewId, guid, ctrl, shift}` を送る。何も無ければ `guid` は null。`PickAt{viewId, 画素, mode = entity}` の問い合わせ（面への配置 FR-PLC-02 とテスト）にも同じ読み戻しで応答する |
| Editor.Core | `SceneView/ScenePickHandler.cs` | `SDEngine.Editor.Core.SceneView.ScenePickHandler` | `OnPicked(Picked)` で `SelectionService` を変える。修飾キーなしは置き換え、Ctrl / Shift は追加（すでに選ばれているものは外す）。修飾キーなしで何も無い所なら選択を空にする。新しい並びを作って、FR-INS-01 の最小の `SelectionService` の `Set` を呼ぶ（`Add` と `Toggle` は表で後ろの FR-EDT-10 が足し、そのときに置き換える。D-PH-17）。ランタイムが止まっていれば何もしない（U-12） |
| Editor.Core | `Sync/RuntimeEventRouter.cs`（変える） | — | `Picked` の受け手として `ScenePickHandler` を登録する |

- エンティティの番号と GUID の対応表は、FR-EDT-14 などで作る表（U-04）を使う。削除した番号を再利用しないので、古いフレームの番号が別のエンティティを指すことは無い。
- ID バッファの毎フレームの描画は、定常状態でヒープを確保しない（D-ENG-37。描くものの並びはメンバに持って `clear()` で使い回す）。

### 手順

1. `IdBufferPass` と `PickReadback` の GPU のテスト（下の 1）を先に書く。描くものの並びは、テストが直接渡す。
2. `IdBufferPass` と `PickReadback` を作る。RenderGraph のパスとして、Editor Overlay の前に登録する（FR-RG-01）。`RenderScene` の描画項目とアイコンを渡す。
3. `Picking` を作り、番号から GUID への変換と `Picked` の中身の単体テスト（下の 2）を通す。
4. `ScenePickHandler` を作る。C# のテスト（下の 3）を先に書く。
5. 統合テスト（下の 4）。Runtime.exe を GPU と Debug Layer を有効にして起動する（D-TST-10）。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/RenderPipeline/IdBufferTests.cpp（受け入れ条件 1 の GPU の部分）
TEST_CASE("the id buffer returns the nearest entity at the requested pixel")
{
    auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
    IdBufferPass pass(**device, 64, 64);
    // 番号 1: 左半分を覆う四角（奥）。番号 2: 中央の小さな四角（手前）。番号 3: 右上のアイコン
    const std::array<IdDraw, 2> draws = {
        IdDraw{.mesh = TestMeshes::Quad(), .world = Translate(-0.5f, 0, 5), .entity_index = 1},
        IdDraw{.mesh = TestMeshes::Quad(), .world = Translate(0, 0, 2) * Scale(0.2f), .entity_index = 2}};
    const std::array<IdIcon, 1> icons = {IdIcon{.position = {0.8f, 0.8f, 3}, .entity_index = 3}};
    pass.Render(draws, icons, TestCameras::LookingAtOrigin());
    CHECK(pass.ReadPixelNow(10, 32) == 1u);    // 左半分
    CHECK(pass.ReadPixelNow(32, 32) == 2u);    // 中央は手前の 2
    CHECK(pass.ReadPixelNow(TestIcons::CenterPixel(icons[0])) == 3u);   // アイコン
    CHECK(pass.ReadPixelNow(60, 60) == 0u);    // 何も無い所
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// 2. Tests/Runtime.Tests/EditorLink/PickingTests.cpp
TEST_CASE("a click is answered with Picked carrying the entity GUID and the modifiers")
{
    // 対応表に (番号 7 → GUID g) を入れ、Ctrl を押したクリック → 読み戻しの結果 7 → Picked{guid = g, ctrl = true, shift = false}
    // 読み戻しの結果 0 → Picked{guid = null}
}
```

```csharp
// 3. Tests/Editor.Tests/SceneView/ScenePickHandlerTests.cs
[Fact]
public void ClickWithoutModifiersReplacesTheSelection()
{
    var selection = new SelectionService();
    selection.Set([IdA], primary: IdA);
    new ScenePickHandler(selection, connected: () => true).OnPicked(new Picked { Guid = IdB });
    Assert.Equal([IdB], selection.Selected);
}

[Theory]
[InlineData(true, false)]
[InlineData(false, true)]
public void CtrlOrShiftClickAddsAndRemoves(bool ctrl, bool shift)
{
    var selection = new SelectionService();
    selection.Set([IdA], primary: IdA);
    var picks = new ScenePickHandler(selection, connected: () => true);
    picks.OnPicked(new Picked { Guid = IdB, Ctrl = ctrl, Shift = shift });
    Assert.Equal([IdA, IdB], selection.Selected);
    picks.OnPicked(new Picked { Guid = IdA, Ctrl = ctrl, Shift = shift });   // 選ばれているものは外す
    Assert.Equal([IdB], selection.Selected);
}

[Fact]
public void ClickOnNothingWithoutModifiersClearsTheSelection() { /* Picked{guid = null} → 選択は空 */ }

// 4. Tests/Editor.UiTests/SceneView/PickingIntegrationTests.cs（受け入れ条件 1。GPU。D-TST-10）
//    シーンのファイル（YAML。FR-EDT-09）で Cube 2 つ（FR-PLC-03）と Light 1 つを置き、カメラを固定する。
//    --test-mode で起動し、それぞれが写る画素とライトのアイコンの画素を InjectInput の左クリック（Ctrl あり / なし）で押す
//    → 届いた Picked の guid、ctrl、shift が期待どおり。何も無い画素は guid が null。PickAt でも同じ GUID が返る。
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 指定した画素で期待するエンティティが選ばれる（`Picked` の `guid`、`ctrl`、`shift`） | `IdBufferTests`（GPU）、`PickingTests`、`ScenePickHandlerTests`、`PickingIntegrationTests`（ECS のエンティティとアイコン） | `Build/test-results.txt`、`Build/test-log.txt` |
| Debug Layer のエラーと警告が 0（NFR-02） | `IdBufferTests` の `GetDebugMessageCount() == 0` と統合テストの Debug Layer の数 | `Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 1 画素の読み戻しを毎回待たずに、次のフレームで受け取れること（`PickAt` の期限 1 秒に十分収まるか）。
- 子ウィンドウでの左クリックと、ギズモ（FR-SV-05）のドラッグの始まりを見分けられるか（ギズモの上ならピックしない。FR-SV-05 を作るときにもう一度確かめる）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. ID バッファは `R32_UINT`（0 は無し、1 からエンティティの番号）と深度を持つ、エディタで表示しているときだけのパスで、12 のパス表の 16（Editor Overlay）の前に置く。置き場所は RenderPipeline（D-RND-10 の (3)）。
2. クリックから選択までは、ランタイムがクリックを受けて自分で読み戻し、イベント `Picked{viewId, guid, ctrl, shift}` を送る（D-EDT-16）。`PickAt` は面への配置とテストで使う。
3. Unity と同じく、すでに選ばれているものを Ctrl / Shift でクリックしたら選択から外す。修飾キーなしで何も無い所をクリックしたら、選択を空にする。
4. ECS のエンティティを ID バッファに描く順番の食い違いは、D-PH-14 で FR-ECS-04 が前に移って無くなった。ECS のエンティティでの統合テストもこの要件で判定する。
