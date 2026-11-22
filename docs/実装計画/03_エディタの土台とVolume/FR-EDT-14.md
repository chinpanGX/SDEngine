# FR-EDT-14 シーン全体送信と差分同期

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-15、3.3 節の U-11、3.4 節「ack（N-21-02）」「digest（N-21-03、X-13、X-17）」「全体送り直しとアセットの参照管理（N-21-06）」「再生状態ごとの書き込み者（N-21-04、X-01）」、規約から作った。メッセージの初版は notes C §3（N-21-01）。FR-EDT-03 の命令の反映、FR-ECS-06 のシーン JSON、FR-TIME-02 の入れ替え（`RebuildFromSceneJson`）の上に作る。

### 受け入れ条件（仕様書のまま）

1. 全体を送った結果と、変更を順に送った結果で、ランタイムのワールドが一致する（CPU テスト）。
2. ack: 適用したあとに、最後の `seq` を載せた ack が返る。
3. 存在しない GUID を指す命令を送ると `rejected` が返り、全体送り直しが起きる（統合テスト）。
4. digest: 故障の注入（`--fault corrupt=<guid>:<field>`）でランタイムの値を変えると、次の確認でずれを見つけ、全体送り直しのあとで一致する（統合テスト）。
5. アセットの保持: 全体送り直しの前後で、同じアセットの読み込み回数が増えない（ランタイムのカウンタで確かめる）。
6. digest のハッシュ関数は、共有のテスト用データで C++ と C# の結果が一致する（両側の L1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Hash64.h/.cpp` | `SDEngine::Hash64()`、`SDEngine::Mix64()` | 自前の hash64（FNV-1a 64 の拡張）と mix64（splitmix64 の終端）（N-21-03、X-17）。定義の細部は「確認したいこと」の 1 |
| Scene | `Scene/SceneDigest.h/.cpp` | `SDEngine::Scene::ComputeSceneDigest()` | エンティティ数と、各エンティティのハッシュを mix64 したものの 64bit の wrapping 加算（順序に依存しない）。対象は、保存されるエンティティの同期するフィールド（Transform を含む）、親子と兄弟の並び順、参照の GUID。`runtimeOnly`、エディタ専用、未知のフィールドは含めない（N-21-03） |
| Scene | `Scene/SyncReceiver.h/.cpp` | `SDEngine::Scene::SyncReceiver` | `epoch` と `seq` を見て命令を反映する。フレームごとに最大 1 回、反映した最後の `seq` と `rejected` を載せた `Ack` を作る。`seq` が飛んだら `NeedResync(SeqGap)` を作り、その `epoch` の残りを捨てる。古い `epoch` の命令は `EpochStale`。`SyncBegin` → `SyncDoc` → `SyncChunk` → `SyncEnd{entityCount, digest}` をステージング用のワールドに作り、数と digest が合えば次のフレームの先頭で入れ替えて `SyncApplied`、合わなければ `SyncFailed`（今のワールドを残す）。`DigestCheck{epoch, seq}` の位置で digest を計算して `DigestResult` を作る（N-21-02、N-21-06） |
| Asset | `Asset/AssetCache.h/.cpp` | `SDEngine::Asset::AssetCache`、`AssetHandle` | `{guid, sub}` をキーにした参照カウント（コンポーネントの中の RAII のハンドル）。新しいワールドの参照を先に増やしてから古いワールドを捨てる。参照が 0 のアセットは暫定値（案）30 秒か、メモリの予算を超えるまで残す。読み込み回数のカウンタを持つ（N-21-06）。Asset は CPU 側のデータだけを持つ（[project-structure](../../project-structure.md)）ので、「GPU のリソースはフェンスを待ってから解放する」は、GPU に転送する RenderPipeline の側で、転送を作るときに行う |
| Runtime.exe | `main.cpp`、`EditorLink.cpp`（変える） | `--fault corrupt=<guid>:<field>` | 適用のあとに、指定したエンティティのフィールドの値を変える（故障の注入）。テストのための引数 |
| Core（メッセージ） | `Protocol/Messages.h`（足す） | `SyncBegin`、`SyncDoc`、`SyncChunk`、`SyncEnd`、`SyncApplied`、`SyncFailed`、`Ack`、`NeedResync`、`DigestCheck`、`DigestResult` | notes C §3.3、§3.6 の名前と本文。`SyncChunk` は暫定値（案）256 KiB 程度に分け、親が子より先 |
| Editor.Core | `Sync/Hash64.cs`、`Sync/SceneDigest.cs` | `Hash64`、`SceneDigest` | C++ と同じ手順の C# 版（X-17） |
| Editor.Core | `Sync/SyncSession.cs` | `SyncSession` | 変更に `seq` を付けて送り、`Ack` を待つ。`rejected` が 1 つでもあれば全体送り直し。ack の遅れ（いちばん古い未確認の `seq` が暫定値（案）5 秒を超え、心拍の `frameIndex` は進むのに `applied` が進まない）で全体送り直し。digest は暫定値（案）5 秒ごと、全体送り直しの直後、再生を止めた直後に確かめ、再生中とギズモのドラッグ中は送らない（X-13）。ずれたら Console に警告を出して全体送り直し。続けて失敗したら（暫定値（案）連続 3 回、または 60 秒以内に 3 回）、自動の送り直しを止めて「同期できません」を出す。きっかけは `Connect`、`DigestMismatch`、`Rejected`、`SeqGap`、`AckStall`、`PlayStop`、`SceneOpen`、`SchemaReload`、`Manual` |

- 1 つの接続の送受信は、FR-EDT-01 の通信スレッドとフレームの先頭の反映（Q-EDT-03）のまま。入れ替えは FR-TIME-02 の `RebuildFromSceneJson` と同じ部品を使う（画面は空にならない）。
- 毎フレーム通る `Ack` の組み立てと digest の確認以外の経路では、ヒープを確保しない（D-ENG-37。命令を受けたフレームは「編集のとき」に入る）。

### 手順

1. `Hash64` と `Mix64` を C++ と C# で作る。共有のテスト用データ（バイト列と期待値の一覧）を置き、両側のテストを先に書く（受け入れ条件 6）。
2. `SceneDigest` を C++ と C# で作る。共有の見本のシーンの digest の期待値もテスト用データに置き、両側で一致を確かめる。
3. `SyncReceiver` を作る。ack、`SeqGap`、`EpochStale`、ステージングの入れ替え、`SyncFailed` のテストを書く（下の 2、3）。
4. 全体と差分の一致のテストを書く（下の 1。受け入れ条件 1）。
5. `AssetCache` を作り、参照カウントと読み込み回数のテストを書く（下の 4）。
6. `SyncSession` を作り、時計を進めるテストで、送り直しのきっかけと「同期できません」を確かめる（下の 5）。
7. `--fault corrupt` を足し、統合テスト（受け入れ条件 3、4）を書く。統合テストは、`Editor.Core` の `SyncSession` を実際の `Runtime.exe --null-render` につなぐ。
8. 数百エンティティ（Q-PLC-06）で digest の計算時間を測って記録する。1 ms を超えたら、エンティティごとのハッシュをキャッシュする（N-21-03）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/FullVersusIncrementalTests.cpp（受け入れ条件 1）
TEST_CASE("applying the edits one by one and sending the whole scene give the same world")
{
    const auto script = LoadSharedEditScript("Sync/edit_script_01.json");  // 作成、削除、親子、値、コンポーネント、Batch
    SDEngine::Scene::Scene incremental;
    SDEngine::Scene::SyncReceiver receiver(incremental);
    for (const auto& command : script.commands)
    {
        receiver.Receive(command);
    }
    receiver.ApplyFrame();

    SDEngine::Scene::Scene full;
    REQUIRE(SDEngine::Scene::LoadSceneJson(full, script.final_scene_json).has_value());
    CHECK(SDEngine::Scene::ComputeSceneDigest(incremental) == SDEngine::Scene::ComputeSceneDigest(full));
    CHECK(nlohmann::json::parse(SDEngine::Scene::WriteSceneJson(incremental)) ==
          nlohmann::json::parse(SDEngine::Scene::WriteSceneJson(full)));
}

// Tests/Runtime.Tests/Scene/SyncReceiverTests.cpp（受け入れ条件 2）
TEST_CASE("one Ack per frame carries the last applied seq and the rejected commands")
{
    // seq 1〜3 を受けて ApplyFrame → Ack{applied = 3}。seq 2 が存在しない GUID → rejected に {2, UnknownEntity}
}

TEST_CASE("a seq gap produces NeedResync and drops the rest of the epoch") { }
TEST_CASE("a SyncEnd with a wrong digest keeps the current world and returns SyncFailed") { }

// Tests/Runtime.Tests/Asset/AssetCacheTests.cpp（受け入れ条件 5 の部品）
TEST_CASE("rebuilding the world keeps loaded assets and does not load them again")
{
    // テスト用のアセットの種類で、参照するエンティティを全体送り直しで作り直しても、読み込み回数が 1 のまま。
    // 参照が 0 になっても、時計を 30 秒進めるまでは残る
}

// Tests/Runtime.Tests/Core/Hash64Tests.cpp（受け入れ条件 6）
TEST_CASE("hash64 and mix64 match the shared test vectors")
{
    for (const auto& vector : LoadSharedHashVectors("Sync/hash64_vectors.json"))
    {
        CHECK(SDEngine::Hash64(vector.bytes) == vector.expected_hash64);
        CHECK(SDEngine::Mix64(vector.input) == vector.expected_mix64);
    }
}
```

```csharp
// Tests/Editor.Tests/Sync/Hash64Tests.cs（受け入れ条件 6。C++ と同じファイル）
[Fact]
public void Hash64_MatchesSharedVectors() { /* hash64_vectors.json の全件 */ }

// Tests/Editor.Tests/Sync/SyncSessionTests.cs
[Fact]
public void Rejected_SchedulesFullResyncWithReasonRejected() { }
[Fact]
public void DigestCheck_IsSentEveryFiveSecondsOnlyWhileStoppedAndNotDragging() { }
[Fact]
public void ThreeFailuresInARow_StopAutomaticResync_AndShowCannotSync() { }

// 統合テスト SyncIntegrationTests.cs（受け入れ条件 3、4）
[Fact]
public async Task CommandForUnknownGuid_IsRejected_AndTriggersFullResync() { }
[Fact]
public async Task CorruptedValue_IsFoundByDigest_AndFixedByFullResync()
{
    // Runtime.exe --null-render --fault corrupt=<guid>:position で起動 → 次の確認で DigestMismatch →
    // 全体送り直し → 次の DigestResult が match
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 全体と差分でワールドが一致 | `FullVersusIncrementalTests` | doctest の結果（`Build/test-log.txt`） |
| 2. ack | `SyncReceiverTests` | doctest の結果 |
| 3. `rejected` から全体送り直し | `SyncIntegrationTests`（`--null-render`） | `Build/test-results.txt` の L2 の行 |
| 4. digest のずれと復旧 | `SyncIntegrationTests`（`--fault corrupt`） | `Build/test-results.txt` の L2 の行 |
| 5. アセットの読み込み回数が増えない | `AssetCacheTests`。実際のアセットでの確認は「確認したいこと」の 3 | doctest の結果 |
| 6. ハッシュ関数の一致 | C++ と C# の `Hash64Tests`、`SceneDigestTests` | `Build/test-log.txt` |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 数百エンティティでの digest の計算時間（上の手順 8）。測った値を記録する。
- 統合テストの待ち時間。digest の間隔はエディタ側の値なので、統合テストでは `SyncSession` の間隔を短くして待ち時間を減らす。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **hash64 の定義と、digest に入れる値のバイト列。** 仕様書は「FNV-1a 64 の拡張」と「mix64（splitmix64 の終端）」とだけ書き、何を拡張するかと、値ごとのバイト列（float、文字列、GUID、ベクトル）を決めていない。おすすめ: hash64 は FNV-1a 64 を 1 バイトずつ回し、最後に mix64 を掛ける。値のバイト列は notes C §4.4 の `bytes(value)` の表に従い、GUID は 32 桁の表記の順の 16 バイトにする。
2. **型情報のハッシュ（FR-EDT-02）と同じ hash64 を使うか。** おすすめ: 使う（FR-EDT-02 の「確認したいこと」の 2）。
3. **受け入れ条件 5 を、実際のアセットで確かめる時期。** 03 の時点では、アセットを参照するコンポーネントと GUID の表（GUID と `.meta`、FR-PRJ-05）がまだ無い。おすすめ: この要件では `AssetCache` の L1（テスト用のアセットの種類）までにし、ランタイムのカウンタを使う統合テストは、アセットを参照するコンポーネントができたとき（FR-PRJ-05 か FR-ECS-04）に足す。それまで、5 の行は「未検証」と書く。
