# FR-SV-04 クリック選択（ID バッファ）

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [23_SceneView](../../仕様書/エディタ/23_SceneView.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[23_SceneView](../../仕様書/エディタ/23_SceneView.md) §2、S-05、前後の関係の注）、Q-PLC-01（ピッキングと同じ GPU の読み戻し、1 フレーム遅れてよい）、U-04（GUID と EnTT の entity の対応表）、U-12（ランタイムが止まっている間はピッキングを無効にする）、D-SCOPE-11（矩形選択は作らない）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（`PickAt` の問い合わせ、期限 1 秒）から作った。選択の入れ物は FR-EDT-10、メッセージの経路は FR-EDT-03（`SendPickResult`）、読み戻しは FR-RHI-01 の `ReadbackBuffer`。

アイコンをクリックで選ぶ部分は、ビューポート内の表示（FR-SV-02。05）のあとに足す（仕様書の注）。

### 受け入れ条件（仕様書のまま）

1. 指定した画素で期待するエンティティが選ばれるテスト。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| RenderPipeline | `EditorPasses/IdBufferPass.h/.cpp`（形式と置き場所は「確認したいこと」の 1） | `IdBufferPass` | 描くものの並び（メッシュ、ワールド行列、エンティティの番号）を受け、番号を ID バッファに書く。深度で手前のものが残る。エディタで表示しているときだけ動く |
| RenderPipeline | `EditorPasses/PickReadback.h/.cpp` | `PickReadback` | 頼まれた画素の 1 つを `ReadbackBuffer` で読み戻す。結果は次のフレーム以降に受け取る（Q-PLC-01）。同じ種類の未処理の頼みは、古いほうを捨てて最新だけ残す（C §3 の一覧の `PickAt` の注） |
| Runtime.exe | `EditorView/Picking.h/.cpp`（置き場所は FR-EDT-07 の「確認したいこと」の 5） | `Picking` | `PickAt{viewId, 画素, mode = entity}` を受けて読み戻しを頼み、番号を GUID の対応表（U-04）で GUID に直して応答する。無ければ null。子ウィンドウのクリックからの道筋は「確認したいこと」の 2 |
| Editor.Core | `SceneView/ScenePickHandler.cs` | `SDEngine.Editor.Core.SceneView.ScenePickHandler` | ピックの結果と修飾キーから `SelectionService`（FR-EDT-10）を変える。修飾キーなしは置き換え、Ctrl / Shift は追加選択（意味の細部は「確認したいこと」の 3）。ランタイムが止まっていれば何もしない（U-12） |

- エンティティの番号と GUID の対応表は、FR-EDT-14 などで作る表（U-04）を使う。削除した番号を再利用しないので、古いフレームの番号が別のエンティティを指すことは無い。
- ID バッファの毎フレームの描画は、定常状態でヒープを確保しない（D-ENG-37。描くものの並びはメンバに持って `clear()` で使い回す）。

### 手順

1. `IdBufferPass` と `PickReadback` の GPU のテスト（下の 1）を先に書く。描くものの並びは、テストが直接渡す（ECS からの取り出しは FR-ECS-04。「確認したいこと」の 4）。
2. `IdBufferPass` と `PickReadback` を作る。RenderGraph のパスとして登録する（FR-RG-01）。
3. `Picking` を作り、番号から GUID への変換の単体テスト（下の 2）を通す。
4. `ScenePickHandler` を作る。C# のテスト（下の 3）を先に書く。
5. 子ウィンドウのクリックから選択までをつなぐ（「確認したいこと」の 2）。
6. 統合テスト（下の 4）。GPU が要る（FR-SV-01 の「確認したいこと」の 1 と同じ）。
7. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// 1. Tests/Runtime.Tests/RenderPipeline/IdBufferTests.cpp（受け入れ条件 1 の GPU の部分）
TEST_CASE("the id buffer returns the nearest entity at the requested pixel")
{
    auto device = SDEngine::RHI::Device::Create({.enable_debug_layer = true});
    IdBufferPass pass(**device, 64, 64);
    // 番号 1: 左半分を覆う四角（奥）。番号 2: 中央の小さな四角（手前）
    const std::array<IdDraw, 2> draws = {
        IdDraw{.mesh = TestMeshes::Quad(), .world = Translate(-0.5f, 0, 5), .entity_index = 1},
        IdDraw{.mesh = TestMeshes::Quad(), .world = Translate(0, 0, 2) * Scale(0.2f), .entity_index = 2}};
    pass.Render(draws, TestCameras::LookingAtOrigin());
    CHECK(pass.ReadPixelNow(10, 32) == 1u);    // 左半分
    CHECK(pass.ReadPixelNow(32, 32) == 2u);    // 中央は手前の 2
    CHECK(pass.ReadPixelNow(60, 5) == 0u);     // 何も無い所
    CHECK((*device)->GetDebugMessageCount() == 0);
}

// 2. Tests/Runtime.Tests/EditorView/PickingTests.cpp
TEST_CASE("a picked index is answered with the entity GUID, and an empty pixel with null")
{
    // 対応表に (番号 7 → GUID g) を入れ、読み戻しの結果 7 → 応答の guid が g。0 → null
}
```

```csharp
// 3. Tests/Editor.Tests/SceneView/ScenePickHandlerTests.cs
[Fact]
public void ClickWithoutModifiersReplacesTheSelection()
{
    var selection = new SelectionService();
    selection.Set([IdA], primary: IdA);
    new ScenePickHandler(selection, connected: () => true).OnPicked(IdB, ClickModifiers.None);
    Assert.Equal([IdB], selection.Selected);
}

[Theory]
[InlineData(ClickModifiers.Ctrl)]
[InlineData(ClickModifiers.Shift)]
public void CtrlOrShiftClickAddsToTheSelection(ClickModifiers modifiers)
{
    var selection = new SelectionService();
    selection.Set([IdA], primary: IdA);
    new ScenePickHandler(selection, connected: () => true).OnPicked(IdB, modifiers);
    Assert.Equal([IdA, IdB], selection.Selected);
}

// 4. 統合テスト（受け入れ条件 1。GPU）: 2 つのエンティティを送り、それぞれが写る画素で PickAt → 応答の GUID が期待どおり。何も無い画素は null。
//    ECS のエンティティが ID バッファに描かれるのは FR-ECS-04 のあと（「確認したいこと」の 4）
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 指定した画素で期待するエンティティが選ばれる | `IdBufferTests`（GPU）、`PickingTests`、`ScenePickHandlerTests`。ECS のエンティティでの統合テストは「確認したいこと」の 4 | `Build/test-log.txt` |
| Debug Layer のエラーと警告が 0（NFR-02） | `IdBufferTests` の `GetDebugMessageCount() == 0` | `Build/test-log.txt` |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 1 画素の読み戻しを毎回待たずに、次のフレームで受け取れること（`PickAt` の期限 1 秒に十分収まるか）。
- 子ウィンドウでの左クリックと、ギズモ（FR-SV-05）のドラッグの始まりを見分けられるか（ギズモの上ならピックしない）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **ID バッファの形式と置き場所（docs の欠け）。** [23_SceneView](../../仕様書/エディタ/23_SceneView.md) §5 は ID バッファを [12_描画](../../仕様書/描画/12_描画.md) が扱うと書くが、12 のパスの表と描画先の表に ID バッファが無い。おすすめ: `R32_UINT`（0 は無し、1 からエンティティの番号）と深度を持つ、エディタで表示しているときだけのパスとして、12 のパスの表の 16（Editor Overlay）の前に足す。置き場所は RenderPipeline。12 を先に書き換える。
2. **クリックから選択までの道筋。** 子ウィンドウのクリックはランタイムが受けるが、メッセージの一覧には `PickAt`（エディタからの問い合わせ）しか無い。21 §4 の図には `Picked` のイベントがある。おすすめ: ランタイムがクリックを受けたら自分で読み戻し、イベント `Picked{viewId, guid, ctrl, shift}` を送る（ランタイムからエディタへの問い合わせは作らない決まりに合う）。`PickAt` は面への配置（05）とテストで使う。
3. **Ctrl / Shift の意味と、何も無い所のクリック。** 仕様書は「Ctrl / Shift で追加選択」。おすすめ: Unity と同じく、すでに選ばれているものを Ctrl / Shift でクリックしたら選択から外す。修飾キーなしで何も無い所をクリックしたら、選択を空にする。
4. **ECS のエンティティを ID バッファに描くのが 05 になること（順番の食い違い）。** 描くものの取り出し（FR-ECS-04）は 05 にある（U-02）。おすすめ: 03 では、ID バッファのパス、読み戻し、`PickAt`、選択までを、描くものの並びを直接渡す GPU のテストで確かめる。ECS のエンティティでの統合テストは FR-ECS-04 のときに足して判定し、それまで状態は「実装済み・未検証」にする。
