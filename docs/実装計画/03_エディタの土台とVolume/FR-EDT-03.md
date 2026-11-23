# FR-EDT-03 編集結果とランタイム応答のやり取り

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-03、3.3 節の U-04、3.4 節「メッセージの形式（N-21-01）」「ack（N-21-02）」の `rejected` のコード、§4 の編集の流れ、決定記録（D-EDT-20。生成物の更新の手順）、規約から作った。メッセージの一覧の初版は notes C §3（N-21-01 で採用）。FR-EDT-01 の通信、FR-ECS-05 の `ComponentRegistry`、FR-ECS-02 の親子の上に作る。通し番号と ack は FR-EDT-14 で足す。メッセージ、命令の適用、イベントの送信は、静的ライブラリ `Runtime/EditorLink/` に置く（D-ENG-52）。

**型情報を広げる（仮 ID D-ENG-70）:** メッセージの本文に、表（`SetFields` の `fields`）、並び（`Batch` の命令、`LogBatch` の `entries`）、入れ子（構造体）、64 bit の整数（FR-EDT-14 の digest）が要る。実装済みの型情報（FR-ECS-05 の `FieldTraits`、`FieldJson`。FR-EDT-02 の `MessageRegistry`、`Tools/ProtocolGen`）は int32 と固定の値の型だけを持つので、表で最初にこれを使うこの要件で、`ftype` に `int64`、`list`、`struct`、メッセージだけの `json` を足す（21 3.4 節「型情報」）。実装済みのコードは作り直さず、足すだけにする（`FieldType::List` と `Struct` の列挙子はすでにある）。

**Scene の持ち方:** FR-EDT-14 で、全体送りのときに `Scene` を `std::unique_ptr` ごと持ち替える（`Scene` はコピーも移動もしない）。`SceneCommandApplier` は `Scene&` をフレームをまたいで持たない（`Apply(Scene&, const Envelope&)` の形にし、呼ぶ側がその時の `Scene` を渡す）。

### 受け入れ条件（仕様書のまま）

1. 送受信を C# と C++ の単体テストで確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Reflection/TypeInfo.h`、`FieldJson.h/.cpp`、`Reflect.h`（足す） | `FieldType::Int64`、`FieldType::Json`、`FieldInfo::element`、`FieldInfo::struct_name`、`StructInfo`、`SDENGINE_STRUCT` | `FieldTraits<int64_t>`（`int64`。JSON は整数）、`FieldTraits<std::vector<T>>`（`list`。要素の `FieldInfo` を `element` に持つ）、`SDENGINE_STRUCT(Type, fields...)` で登録した構造体（`struct`。`struct_name` で `TypeRegistry` の `StructInfo` を引く）、`FieldTraits<nlohmann::json>`（`json`。JSON のまま。コンポーネントの登録では使えないよう `static_assert` で止める）。`FieldToJson` / `FieldFromJson` をこの 4 つに足す。失敗は今と同じ `FieldError` |
| Core、EditorLink | `Core/Reflection/SchemaWriter.cpp`、`Runtime/EditorLink/Protocol/ProtocolWriter.cpp`（足す） | — | `protocol.json` と `schema.json` に、`structs`（構造体の名前とフィールド）と、フィールドの `element`、`struct` を書く |
| ツール | `Tools/ProtocolGen/ProtocolGenerator.cs`（足す） | `MapField` | `int64` → `long`、`list` → `IReadOnlyList<要素の型>`（既定は空）、`struct` → 生成した record、`json` → `JsonNode?`。`structs` から record を作る。今 `JsonNode?` に落としている `vec*`、`quat`、`color`、`ref` はそのまま |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | ドキュメントの命令: `CreateEntity`、`DestroyEntity`、`Reparent`、`AddComponent`、`RemoveComponent`、`SetFields`、`Batch`。制御: `SetSelection`。イベント: `LogBatch`、`Stats`、`GizmoBegin` / `GizmoUpdate` / `GizmoEnd` / `GizmoCancel`。問い合わせ: `PickAt` と応答、`DumpWorld` と応答 | 名前と本文の要点は notes C §3.3〜§3.6。エンティティは GUID で指す（U-04）。`SetFields` の `fields` は `json`（フィールド名か `a.b` / `a[2]` の経路から値への JSON の object）。`Batch` の `commands` は構造体 `BatchItem{type, body}` の `list`（`body` は `json`）。`LogBatch` の `entries` は構造体 `LogEntryMessage{level, time, category, message, file, line, asset}` の `list`。`Stats` は `{fps, cpuMs, gpuMs, debugLayerEnabled, debugLayerErrorCount}`（`gpuMs` は測っていないとき負の値）。`DumpWorld{guid}` は、`guid` が空ならエンティティ数を、そうでなければそのエンティティの全コンポーネントの値を `json` で返す（テストと診断用。notes C §3。FR-PLC-05 などの統合テストが使う）。`SetTool` は FR-EDT-05 で足してある |
| EditorLink | `Runtime/EditorLink/SceneCommandApplier.h/.cpp` | `SDEngine::EditorLink::SceneCommandApplier` | ドキュメントの命令を `Scene` に反映する（D-ENG-52 の「メッセージの適用」）。`Scene` の公開の関数と FR-ECS-05 の `ComponentRegistry` だけを使う。`Apply(Scene&, const Envelope&)` は `Result<void, SceneError>`。失敗のコードは `UnknownType`（知らない `type` の命令）、`UnknownEntity`、`UnknownComponent`、`UnknownField`、`BadValue`、`DuplicateGuid`、`HierarchyCycle`（FR-ECS-02 の `SetParent` の失敗）、`Internal`（21 3.4 節の ack。`EpochStale` は FR-EDT-14。`SceneError` に足す。FR-ECS-01）。失敗しても続く命令の反映を続ける。`Batch` は並びの順に反映する |
| EditorLink | `Runtime/EditorLink/EditorSession.cpp`（足す） | `EditorSession` | フレームの先頭で受信キューの命令をまとめて `SceneCommandApplier` に渡す（Q-EDT-03）。命令を処理する所は例外を捕まえる境目（D-ENG-24、D-ENG-41）。イベントを送る窓口（`SendLogBatch`、`SendStats`、`SendGizmo*`、`SendPickResult`）。`DumpWorld` に答える。ライブラリに置くので、テストの exe からリンクして確かめられる |
| EditorLink | `Runtime/EditorLink/StatsSender.h/.cpp` | `SDEngine::EditorLink::StatsSender` | `Update(now, const StatsSample&)` をメインループから毎フレーム呼び、前回から 100 ms 以上たっていれば `Stats` を送る（10 Hz まで。21 3.4 節）。時刻を引数で受け、テストで進める。確保しない（D-ENG-37） |
| Runtime.exe | `main.cpp`（変える） | — | 1 フレームの CPU 時間（メインループの 1 回）と、Debug Layer の有無とエラー数を `StatsSample` にして `StatsSender` に渡す。GPU 時間は負の値（未計測）を渡し、Display Stats（FR-DBG-02）が `FrameStats` の値に替える |
| Editor.Core | `Sync/EditCommandBuilder.cs` | `EditCommandBuilder` | FR-ECS-06 の `SceneDocument.Changed`（変更の通知）を受けて命令の `Envelope` を作り、FR-EDT-05 の `IRuntimeChannel` で送る。1 回の通知の `FieldsChanged` は 1 つの `SetFields` にまとめる。止まっているあいだは送らない（つないだときの全体送りで追いつく。FR-EDT-14）。通し番号は FR-EDT-14 の `SyncSession` が付ける |
| Editor.Core | `Sync/StatsHandler.cs` | `StatsHandler` | `RuntimeEventRouter` の `Stats` の受け手。FR-EDT-05 の `StatusBarViewModel.SetStats` を呼ぶ（`Editor/App.xaml.cs` でつなぐ） |
| Editor.Core | `Sync/RuntimeEventRouter.cs` | `RuntimeEventRouter` | ランタイムからのイベントと応答を、種類ごとの受け手（ログ、統計、ピッキング、ギズモ）に UI スレッドで渡す。受け手が無い種類は数えて無視する（未知の `evt` と同じ。N-21-01） |

- ログ、ピッキング、ギズモの中身を作るのは、それぞれの要件（FR-EDT-12、FR-SV-04、FR-SV-05）。この要件はメッセージと送受信の経路までを作る。`Stats` は、この要件が送信（`StatsSender`）とステータスバーへのつなぎ（`StatsHandler`）まで作り、Display Stats（FR-DBG-02）は値の元を `FrameStats` に替えるだけにする。
- 選択（`SetSelection`）は最新が勝つ制御のコマンドで、ドキュメントの命令ではない（notes C §3.4。digest の対象外。21 3.4 節）。

### 手順

0. 型情報に `int64`、`list`、`struct`、`json` を足す。C++ の `FieldJson` の往復のテストと、`ProtocolGen` の生成のテスト（下の 0）を先に書く。
1. 命令とイベントのメッセージを登録し、`Tools/sd.ps1 protocol`（FR-EDT-02。D-EDT-20）で `Editor/Editor.Core/Protocol/protocol.json` と `Protocol/Generated/` を書き直す（D-ENG-52）。
2. `SceneCommandApplier` を作る。命令ごとの反映と、失敗のコードのテストを先に書く（下の 1）。
3. `EditCommandBuilder` を作り、編集から作った命令の JSON のテストを書く（下の 2）。
4. `RuntimeEventRouter` を作り、見本のイベントの JSON から受け手が呼ばれるテストを書く（下の 3）。
5. 見本の JSON（命令とイベント）を `Tests/Data/Protocol/messages/`（D-TST-09）に足し、FR-EDT-01 の往復のテストに入れる。C# が作った命令の JSON を C++ が反映する組み合わせを、見本で確かめる（下の 4）。

### テストコード

```cpp
// Tests/Runtime.Tests/Core/FieldJsonCollectionTests.cpp（0。型情報を広げた分）
TEST_CASE("int64, list, struct and json fields round trip through JSON")
{
    // int64 の最小値と最大値、要素 3 つの list<int32>、入れ子の struct、object の json を書いて読み戻すと同じ値。
    // 型の違う要素を持つ list は BadValue で、失敗しても out を変えない
}

// Tests/Runtime.Tests/EditorLink/StatsSenderTests.cpp
TEST_CASE("Stats is sent at most every 100 ms") { /* 時刻を 30 ms ずつ進めて 10 回 Update → 送ったのは 3 回 */ }

// Tests/Runtime.Tests/EditorLink/SceneCommandApplierTests.cpp（受け入れ条件 1: C++ の受信）
TEST_CASE("each document command changes the world as described")
{
    SDEngine::Scene::Scene scene;
    SDEngine::EditorLink::SceneCommandApplier applier;
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_root.json")).has_value());
    REQUIRE(applier.Apply(scene, ParseSample("CreateEntity_child.json")).has_value());   // parent = root、index = 0
    REQUIRE(applier.Apply(scene, ParseSample("SetFields_transform_localPosition.json")).has_value());
    const auto child = scene.FindEntity(SampleGuid("child"));
    REQUIRE(child.has_value());
    CHECK(child->Get<SDEngine::Scene::Transform>().local_position == SDEngine::Vector3{1.0f, 2.0f, 3.0f});  // ValueTypes.h の型
    REQUIRE(applier.Apply(scene, ParseSample("DestroyEntity_root.json")).has_value());
    CHECK(scene.GetEntityCount() == 0);  // 子孫も消える
}

TEST_CASE("a failing command reports its code and the following commands are still applied")
{
    // 存在しない GUID の SetFields → UnknownEntity、未知の型の AddComponent → UnknownComponent、
    // 未知のフィールド → UnknownField、型違いの値 → BadValue、生きている GUID の CreateEntity → DuplicateGuid、
    // 親子が輪になる Reparent → HierarchyCycle、知らない type の命令 → UnknownType。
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
// Tests/Editor.Tests/Protocol/ProtocolGeneratorTests.cs（0）
[Fact]
public void Int64ListStructAndJsonFields_AreGeneratedAsLongListRecordAndJsonNode() { }

// Tests/Editor.Tests/Sync/StatsHandlerTests.cs
[Fact]
public void StatsSample_IsShownInTheStatusBar() { /* 見本 Stats.json → StatusBarViewModel の CPU / GPU と Debug Layer の文字 */ }

// Tests/Editor.Tests/Sync/EditCommandBuilderTests.cs（受け入れ条件 1: C# の送信）
[Fact]
public void MovingAnEntity_ProducesOneSetFieldsWithAllChangedTransformFields()
{
    // SceneDocument.SetFields で localPosition と localRotation を 1 回で変える → Changed が 1 回 →
    // FakeRuntimeChannel（FR-EDT-05）の LastSent<SetFields>() に 2 つ（型情報の名前。D-ENG-61 (7)）
}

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
| （部品）型情報の広げた分 | `FieldJsonCollectionTests`、`ProtocolGeneratorTests`、生成物が最新（FR-EDT-02 の L1） | `Build/test-log.txt` |
| 1. 送受信（C++） | `SceneCommandApplierTests`、`RuntimeEventTests`、`StatsSenderTests` | doctest の結果（`Build/test-log.txt`） |
| 1. 送受信（C#） | `EditCommandBuilderTests`、`RuntimeEventRouterTests`、`StatsHandlerTests` | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- `SetFields` の経路（`a.b`、`a[2]`）を、`ComponentRegistry` の操作で 1 つのフィールドだけ書き換える形にできるか。できなければ、コンポーネントを JSON にして書き換え、戻す（1 回の編集ごとなので、毎フレームの確保には入らない）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- この要件の確認したいことは無かった。FR-EDT-01 に従うとしていたメッセージの置き場所は、静的ライブラリ `Runtime/EditorLink/`（D-ENG-52）に決まったので、メッセージ、命令の適用（`SceneCommandApplier`）、イベントの送信を EditorLink に置く。共有のテスト用データは `Tests/Data/Protocol/`（D-TST-09）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 型情報に `int64`、`list`、`struct`、メッセージだけの `json` を足すのは、表で最初にそれが要るこの要件にする（仮 ID D-ENG-70。21 3.4 節「型情報」）。digest の 64 bit は `int64` で運ぶ（uint64 のビット列。fileID と同じ扱い）。Rendering Debugger（FR-DBG-01）、Render Graph Viewer（FR-DBG-04）、全体送り（FR-EDT-14）はこれを使う。
2. エディタ側の送信の道筋: `SceneDocument.Changed`（FR-ECS-06）→ `EditCommandBuilder` → `IRuntimeChannel`（FR-EDT-05）。Undo（FR-EDT-08）の確かめで使う送信先の偽物は、FR-EDT-05 の `FakeRuntimeChannel` にする（`FakeChangeSink` は作らない）。
3. ack の `rejected` のコードに `UnknownType` と `HierarchyCycle` を足した（仮 ID D-EDT-24。21 3.4 節）。
4. `Stats` の送信とステータスバーへのつなぎは、この要件で作る。FR-DBG-02 は値の元を `FrameStats` に替える。
5. `DumpWorld` は notes C §3 の一覧（N-21-01 で採用）にあるので、この要件でメッセージと答えを作る（FR-PLC-05 などの統合テストが使う）。
6. `SceneCommandApplier` は `Scene&` を持たず、`Apply(Scene&, const Envelope&)` で受ける（FR-EDT-14 の `Scene` の持ち替えのため）。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

1. 並びのフィールドの最小の形（`FieldTraits<std::vector<T>>`、`FieldInfo::element`、型情報の `element`）は、この要件だけで作る（決めたことの 1。D-ENG-70）。基本コンポーネントの Inspector 表示（FR-INS-05）は、これを使って Mesh Renderer の `materials` を登録し、YAML の並びと C# の `FieldSchema.Element` だけを足す（FR-INS-05 の決めたこと（D-PH-37）の 1）。impl/03 の実装（この要件は fa77d84）と同じ分け方。
