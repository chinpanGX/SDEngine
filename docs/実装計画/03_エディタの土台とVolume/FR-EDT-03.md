# FR-EDT-03 編集結果とランタイム応答のやり取り

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-03、3.3 節の U-04、3.4 節「メッセージの形式（N-21-01）」「ack（N-21-02）」の `rejected` のコード、§4 の編集の流れ、決定記録（D-EDT-20。生成物の更新の手順）、規約から作った。メッセージの一覧の初版は notes C §3（N-21-01 で採用）。FR-EDT-01 の通信、FR-ECS-05 の `ComponentRegistry`、FR-ECS-02 の親子の上に作る。通し番号と ack は FR-EDT-14 で足す。メッセージ、命令の適用、イベントの送信は、静的ライブラリ `Runtime/EditorLink/` に置く（D-ENG-52）。

### 受け入れ条件（仕様書のまま）

1. 送受信を C# と C++ の単体テストで確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | ドキュメントの命令: `CreateEntity`、`DestroyEntity`、`Reparent`、`AddComponent`、`RemoveComponent`、`SetFields`、`Batch`。制御: `SetSelection`。イベント: `LogBatch`、`Stats`、`GizmoBegin` / `GizmoUpdate` / `GizmoEnd` / `GizmoCancel`。問い合わせ: `PickAt` と応答 | 名前と本文の要点は notes C §3.3〜§3.6。エンティティは GUID で指す（U-04）。`SetFields` の `fields` は、フィールド名か `a.b` / `a[2]` の経路から値への表 |
| EditorLink | `Runtime/EditorLink/SceneCommandApplier.h/.cpp` | `SDEngine::EditorLink::SceneCommandApplier` | ドキュメントの命令を `Scene` に反映する（D-ENG-52 の「メッセージの適用」）。`Scene` の公開の関数と FR-ECS-05 の `ComponentRegistry` だけを使う。`Apply(const Envelope&)` は `Result<void, SceneError>`。失敗のコードは `UnknownEntity`、`UnknownComponent`、`UnknownField`、`BadValue`、`DuplicateGuid`、`Internal`（N-21-02。`EpochStale` は FR-EDT-14。`SceneError` に足す。FR-ECS-01）。失敗しても続く命令の反映を続ける。`Batch` は並びの順に反映する |
| EditorLink | `Runtime/EditorLink/EditorSession.cpp`（足す） | `EditorSession` | フレームの先頭で受信キューの命令をまとめて `SceneCommandApplier` に渡す（Q-EDT-03）。命令を処理する所は例外を捕まえる境目（D-ENG-24、D-ENG-41）。イベントを送る窓口（`SendLogBatch`、`SendStats`、`SendGizmo*`、`SendPickResult`）。ライブラリに置くので、テストの exe からリンクして確かめられる |
| Editor.Core | `Sync/EditCommandBuilder.cs` | `EditCommandBuilder` | エディタのデータへの編集（FR-ECS-06 の `SceneDocument`）から、命令の `Envelope` を作る。1 回の編集で変わる複数のフィールドは 1 つの `SetFields` にまとめる |
| Editor.Core | `Sync/RuntimeEventRouter.cs` | `RuntimeEventRouter` | ランタイムからのイベントと応答を、種類ごとの受け手（ログ、統計、ピッキング、ギズモ）に UI スレッドで渡す。受け手が無い種類は数えて無視する（未知の `evt` と同じ。N-21-01） |

- ログ、統計、ピッキング、ギズモの中身を作るのは、それぞれの要件（FR-EDT-12、FR-DBG-02、FR-SV-04、FR-SV-05）。この要件はメッセージと送受信の経路までを作る。
- 選択（`SetSelection`）は最新が勝つ制御のコマンドで、ドキュメントの命令ではない（notes C §3.4。digest の対象外。21 3.4 節）。

### 手順

1. 命令とイベントのメッセージを登録し、`Tools/sd.ps1 protocol`（FR-EDT-02。D-EDT-20）で `Editor/Editor.Core/Protocol/protocol.json` と `Protocol/Generated/` を書き直す（D-ENG-52）。
2. `SceneCommandApplier` を作る。命令ごとの反映と、失敗のコードのテストを先に書く（下の 1）。
3. `EditCommandBuilder` を作り、編集から作った命令の JSON のテストを書く（下の 2）。
4. `RuntimeEventRouter` を作り、見本のイベントの JSON から受け手が呼ばれるテストを書く（下の 3）。
5. 見本の JSON（命令とイベント）を `Tests/Data/Protocol/messages/`（D-TST-09）に足し、FR-EDT-01 の往復のテストに入れる。C# が作った命令の JSON を C++ が反映する組み合わせを、見本で確かめる（下の 4）。

### テストコード

```cpp
// Tests/Runtime.Tests/EditorLink/SceneCommandApplierTests.cpp（受け入れ条件 1: C++ の受信）
TEST_CASE("each document command changes the world as described")
{
    SDEngine::Scene::Scene scene;
    SDEngine::EditorLink::SceneCommandApplier applier(scene);
    REQUIRE(applier.Apply(ParseSample("CreateEntity_root.json")).has_value());
    REQUIRE(applier.Apply(ParseSample("CreateEntity_child.json")).has_value());   // parent = root、index = 0
    REQUIRE(applier.Apply(ParseSample("SetFields_transform_localPosition.json")).has_value());
    const auto child = scene.FindEntity(SampleGuid("child"));
    REQUIRE(child.has_value());
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Float3{1.0f, 2.0f, 3.0f});
    REQUIRE(applier.Apply(ParseSample("DestroyEntity_root.json")).has_value());
    CHECK(scene.GetEntityCount() == 0);  // 子孫も消える
}

TEST_CASE("a failing command reports its code and the following commands are still applied")
{
    // 存在しない GUID の SetFields → UnknownEntity、未知の型の AddComponent → UnknownComponent、
    // 未知のフィールド → UnknownField、型違いの値 → BadValue、生きている GUID の CreateEntity → DuplicateGuid。
    // 失敗のあとの CreateEntity は反映される
}

TEST_CASE("a Batch applies its commands in order") { /* 作成 → 親子 → 値の順の Batch */ }

// Tests/Runtime.Tests/EditorLink/RuntimeEventTests.cpp（受け入れ条件 1: C++ の送信）
TEST_CASE("runtime events are written to the shared sample JSON")
{
    // EditorSession の送信の窓口で LogBatch、Stats、GizmoBegin〜Cancel、PickAt の応答を作って書き、
    // Tests/Data/Protocol/messages/ の見本と一致する
}
```

```csharp
// Tests/Editor.Tests/Sync/EditCommandBuilderTests.cs（受け入れ条件 1: C# の送信）
[Fact]
public void MovingAnEntity_ProducesOneSetFieldsWithAllChangedTransformFields() { /* localPosition と localRotation を 1 つに（型情報の名前。D-ENG-61 (7)） */ }

[Fact]
public void CreatingAChild_ProducesCreateEntityWithParentAndIndex() { /* 見本 CreateEntity_child.json と一致 */ }

// Tests/Editor.Tests/Sync/RuntimeEventRouterTests.cs（受け入れ条件 1: C# の受信）
[Fact]
public void LogBatchSample_IsDeliveredToTheLogHandlerOnTheUiContext() { /* 見本 LogBatch.json */ }

[Fact]
public void UnknownEventType_IsCountedAndIgnored() { }
```

- C# の `EditCommandBuilderTests` が作る JSON と、C++ の `SceneCommandApplierTests` が読む見本を同じファイルにして、両側を結ぶ（置き場所は `Tests/Data/Protocol/messages/`。D-TST-09）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 送受信（C++） | `SceneCommandApplierTests`、`RuntimeEventTests` | doctest の結果（`Build/test-log.txt`） |
| 1. 送受信（C#） | `EditCommandBuilderTests`、`RuntimeEventRouterTests` | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- `SetFields` の経路（`a.b`、`a[2]`）を、`ComponentRegistry` の操作で 1 つのフィールドだけ書き換える形にできるか。できなければ、コンポーネントを JSON にして書き換え、戻す（1 回の編集ごとなので、毎フレームの確保には入らない）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- この要件の確認したいことは無かった。FR-EDT-01 に従うとしていたメッセージの置き場所は、静的ライブラリ `Runtime/EditorLink/`（D-ENG-52）に決まったので、メッセージ、命令の適用（`SceneCommandApplier`）、イベントの送信を EditorLink に置く。共有のテスト用データは `Tests/Data/Protocol/`（D-TST-09）。
