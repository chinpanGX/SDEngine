# FR-EDT-14 シーン全体送信と差分同期

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-15、3.3 節の U-11、3.4 節「ack（N-21-02）」「digest（N-21-03、X-13、X-17）」「全体送り直しとアセットの参照管理（N-21-06）」「再生状態ごとの書き込み者（N-21-04、X-01）」、D-CNV-09（サブアセットは `{"guid", "fileID"}`）、D-ENG-52（メッセージの適用は `Runtime/EditorLink/`）、D-TST-09、決定記録（D-ENG-59）、規約から作った。メッセージの初版は notes C §3（N-21-01）。FR-EDT-03 の命令の反映、FR-ECS-06 のシーンのファイル（YAML）、FR-EDT-13 の接続の管理、GUID と .meta（FR-PRJ-05）、描画データの受け渡し（FR-ECS-04）の上に作る。表の順（D-PH-14）では、再生と停止（FR-TIME-02）より前にあるので、ワールドの入れ替え（`RebuildFromSceneYaml`）はこの要件で作り、FR-TIME-02 の停止でも使う。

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
| Core | `Core/Hash64.h/.cpp`（FR-EDT-02 で作ったもの。足す） | `SDEngine::Hash64()`、`SDEngine::Mix64()` | 自前の hash64 と mix64（splitmix64 の終端）（N-21-03、X-17）。hash64 は FNV-1a 64 を 1 バイトずつ回し、最後に mix64 を掛ける。型情報のハッシュ（FR-EDT-02）と同じ関数で、FR-EDT-02 が同じ定義で作り、`Mix64` も公開してある |
| Scene | `Scene/SceneDigest.h/.cpp` | `SDEngine::Scene::ComputeSceneDigest()` | エンティティ数と、各エンティティのハッシュを mix64 したものの 64bit の wrapping 加算（順序に依存しない）。対象は、保存されるエンティティの同期するフィールド（Transform を含む）、親子と兄弟の並び順、参照の GUID と、参照している VolumeProfile と Material のドキュメント（21 3.4 節）。ドキュメントは、参照の GUID の重なりを除き、1 つにつき `mix64(hash64(kind, 中身の正規バイト列))` を同じ wrapping 加算に入れる（notes C §4.4 の `digest(doc)`。中身の正規バイト列は、ドキュメントのフィールドを型情報の順に `bytes(value)` で並べたもの）。`runtime_only`、エディタ専用、未知のフィールドは含めない（N-21-03）。値のバイト列は notes C §4.4 の `bytes(value)` の表に従い、GUID は 32 桁の表記（D-CNV-09）の順の 16 バイトにする |
| Scene | `Scene/DocumentDigest.h/.cpp` | `SDEngine::Scene::DocumentDigestRegistry` | 参照しているドキュメントの digest を返す口を、ドキュメントの種類（`VolumeProfile`、`Material`）ごとに登録する。Volume Profile はこの要件で登録する（FR-VOL-02 のランタイムの Profile）。Material は、Material のファイルを読む要件（D-ENG-60）が同じ口に登録する。まだ登録の無い種類の参照は、GUID だけを入れる |
| Scene | `Scene/SceneHolder.h/.cpp` | `SDEngine::Scene::SceneHolder` | 今の `Scene` を `std::unique_ptr<Scene>` で持つ（`Scene` はコピーも移動もしない。FR-ECS-01 の実装）。`Get()` と、フレームの先頭でだけ呼ぶ `Replace(std::unique_ptr<Scene>)`。Runtime.exe はこれを持ち、システム（FR-ECS-03 の `SystemContext`）、`SceneCommandApplier`（FR-EDT-03）、描画データの取り出し（FR-ECS-04）には、フレームごとに `Get()` の `Scene&` を渡す。`Scene&` をフレームをまたいで持たない |
| Scene | `Scene/WorldSwap.h/.cpp` | `SDEngine::Scene::RebuildFromSceneYaml()` | シーンのファイルと同じ YAML の文字列（`SyncDoc` の中身。D-ENG-59 (E)）から、新しい `std::unique_ptr<Scene>` を `LoadSceneYaml`（FR-ECS-06）で作って返す（`Result<std::unique_ptr<Scene>, SceneLoadError>`）。成功したら呼ぶ側が次のフレームの先頭で `SceneHolder::Replace` で入れ替え、古い `Scene` を捨てる。失敗したら今のワールドを残す。全体送りの入れ替えと、FR-TIME-02 の停止の入れ替えで使う |
| EditorLink | `Runtime/EditorLink/Sync/SyncReceiver.h/.cpp` | `SDEngine::EditorLink::SyncReceiver` | `SceneHolder&` を受けて作る。`epoch` と `seq` を見て命令を反映する（反映はそのフレームの `holder.Get()` に `SceneCommandApplier::Apply` で行う）。フレームごとに最大 1 回、反映した最後の `seq` と `rejected` を載せた `Ack` を作る。`seq` が飛んだら `NeedResync(SeqGap)` を作り、その `epoch` の残りを捨てる。古い `epoch` の命令は `EpochStale`。`SyncBegin` → `SyncDoc` → `SyncChunk` → `SyncEnd{entityCount, digest}` をステージング用のワールドに作り（`RebuildFromSceneYaml`）、数と digest が合えば次のフレームの先頭で入れ替えて `SyncApplied`、合わなければ `SyncFailed`（今のワールドを残す）。`DigestCheck{epoch, seq}` の位置で digest を計算して `DigestResult` を作る（N-21-02、N-21-06） |
| Asset | `Asset/AssetCache.h/.cpp` | `SDEngine::Asset::AssetCache`、`AssetHandle` | `{guid, fileID}`（D-CNV-09）をキーにした参照カウント（コンポーネントの中の RAII のハンドル）。新しいワールドの参照を先に増やしてから古いワールドを捨てる。参照が 0 のアセットは暫定値（案）30 秒か、メモリの予算を超えるまで残す。読み込み回数のカウンタを持ち、読み込むたびに GUID と回数をログに 1 行書く（統合テストは、この行を FR-EDT-12 のログの受け取りで数える）（N-21-06）。Asset は CPU 側のデータだけを持つ（[project-structure](../../project-structure.md)）ので、「GPU のリソースはフェンスを待ってから解放する」は、GPU に転送する RenderPipeline の側で、転送を作るときに行う |
| Runtime.exe、EditorLink | `main.cpp`、`Runtime/EditorLink/EditorSession.cpp`（変える） | `--fault corrupt=<guid>:<field>` | 適用のあとに、指定したエンティティのフィールドの値を変える（故障の注入）。テストのための引数 |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `SyncBegin`、`SyncDoc`、`SyncChunk`、`SyncEnd`、`SyncApplied`、`SyncFailed`、`Ack`、`NeedResync`、`DigestCheck`、`DigestResult` | notes C §3.3、§3.6 の名前と本文。digest は FR-EDT-03 で足した `int64`（uint64 のビット列。仮 ID D-ENG-70）、`Ack` の `rejected` は構造体 `{seq, code}` の `list`。`SyncChunk` は暫定値（案）256 KiB 程度に分け、親が子より先 |
| Editor.Core | `Sync/SceneDigest.cs` | `SceneDigest` | C++ と同じ手順の C# 版（X-17）。`Hash64`（C#）は、エディタ側のデータ保持（FR-ECS-06）でコンポーネントの fileID のために作ったものを使う |
| Editor.Core | `Sync/SyncSession.cs` | `SyncSession` | 変更に `seq` を付けて送り、`Ack` を待つ。`rejected` が 1 つでもあれば全体送り直し。ack の遅れ（いちばん古い未確認の `seq` が暫定値（案）5 秒を超え、心拍の `frameIndex` は進むのに `applied` が進まない）で全体送り直し。digest は暫定値（案）5 秒ごと、全体送り直しの直後、再生を止めた直後に確かめ、再生中とギズモのドラッグ中は送らない（X-13）。ずれたら Console に警告を出して全体送り直し。続けて失敗したら（暫定値（案）連続 3 回、または 60 秒以内に 3 回）、自動の送り直しを止めて「同期できません」を出す。きっかけは `Connect`、`DigestMismatch`、`Rejected`、`SeqGap`、`AckStall`、`PlayStop`、`SceneOpen`、`SchemaReload`、`Manual`、`DocumentReload`（ファイル監視でドキュメントを読み直したとき。FR-PRJ-03 で足す。D-EDT-32 (1)） |
| Editor.Core | `Connection/RuntimeConnectionManager.cs`（変える） | — | Connected にする時点を、`RuntimeReady` から、接続のときの全体送り（きっかけ `Connect`）の `SyncApplied` を受けたときに移す（FR-EDT-13 の「決めたこと」の 1） |

- 1 つの接続の送受信は、FR-EDT-01 の通信スレッドとフレームの先頭の反映（Q-EDT-03）のまま。入れ替えは `RebuildFromSceneYaml` で行い、成功するまで今のワールドを描き続ける（画面は空にならない）。入れ替えはフレームの先頭で行い、描画データ（FR-ECS-04 の `RenderScene`）は入れ替えのあとに取り出す。
- 再生の状態（FR-TIME-01、02）はまだ無いので、`SyncSession` は常に Stopped として digest を送る。再生中に送らない判定と、きっかけ `PlayStop` の送り直しは、FR-TIME-02 で `WriterPolicy` とともにつなぐ。
- 毎フレーム通る `Ack` の組み立てと digest の確認以外の経路では、ヒープを確保しない（D-ENG-37。命令を受けたフレームは「編集のとき」に入る）。

### 手順

1. C++ の `Hash64` と `Mix64` は FR-EDT-02、C# 版は FR-ECS-06 で作ったものを使う。共有のテスト用データ（バイト列と期待値の一覧。`Tests/Data/Protocol/hash64_vectors.json`。D-TST-09。FR-EDT-02 で作ったもの）での両側のテスト（FR-ECS-06 で書いたもの）が通ることを、受け入れ条件 6 の証拠にする。
2. `SceneDigest` を C++ と C# で作る。共有の見本のシーンの digest の期待値もテスト用データに置き、両側で一致を確かめる。
3. `RebuildFromSceneYaml` を作り、失敗したとき今のワールドが残るテストを先に書く。`SyncReceiver` を作る。ack、`SeqGap`、`EpochStale`、ステージングの入れ替え、`SyncFailed` のテストを書く（下の 2、3）。
4. 全体と差分の一致のテストを書く（下の 1。受け入れ条件 1）。
5. `AssetCache` を作り、参照カウントと読み込み回数のテストを書く（下の 4）。
6. `SyncSession` を作り、時計を進めるテストで、送り直しのきっかけと「同期できません」を確かめる（下の 5）。`RuntimeConnectionManager` の Connected を `SyncApplied` に移し、FR-EDT-13 のテストを直す。
7. `--fault corrupt` を足し、統合テスト（受け入れ条件 3、4、5）を `Tests/Editor.UiTests/Sync/` に書く（D-TST-09）。統合テストは、`Editor.Core` の `SyncSession` を実際の `Runtime.exe --null-render` につなぐ（描いた結果を確かめないので GPU は使わない。D-TST-10）。受け入れ条件 5 は、Volume の Profile（FR-PRJ-05 で GUID で指す。D-VOL-11）を参照するエンティティを持つシーンで、全体送り直しの前後のアセットの読み込みのログの行を数える。
8. 数百エンティティ（Q-PLC-06）で digest の計算時間を測って記録する。1 ms を超えたら、エンティティごとのハッシュをキャッシュする（N-21-03）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/FullVersusIncrementalTests.cpp（受け入れ条件 1）
TEST_CASE("applying the edits one by one and sending the whole scene give the same world")
{
    const auto script = LoadSharedEditScript("Sync/edit_script_01.json");  // 作成、削除、親子、値、コンポーネント、Batch
    SDEngine::Scene::SceneHolder incremental(std::make_unique<SDEngine::Scene::Scene>());
    SDEngine::EditorLink::SyncReceiver receiver(incremental);
    for (const auto& command : script.commands)
    {
        receiver.Receive(command);
    }
    receiver.ApplyFrame();

    SDEngine::Scene::Scene full;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(full, script.final_scene_yaml).has_value());   // SyncDoc と同じ YAML の文字列（D-ENG-59 (E)）
    CHECK(SDEngine::Scene::ComputeSceneDigest(incremental.Get()) == SDEngine::Scene::ComputeSceneDigest(full));
    CHECK(SDEngine::Scene::WriteSceneYaml(incremental.Get()) == SDEngine::Scene::WriteSceneYaml(full));
}

// Tests/Runtime.Tests/EditorLink/SyncReceiverTests.cpp（受け入れ条件 2）
TEST_CASE("one Ack per frame carries the last applied seq and the rejected commands")
{
    // seq 1〜3 を受けて ApplyFrame → Ack{applied = 3}。seq 2 が存在しない GUID → rejected に {2, UnknownEntity}
}

TEST_CASE("a seq gap produces NeedResync and drops the rest of the epoch") { }
TEST_CASE("a SyncEnd with a wrong digest keeps the current world and returns SyncFailed") { }
TEST_CASE("a successful SyncEnd replaces the Scene through SceneHolder at the start of the next frame") { /* Get() の指す先が替わり、古い Scene の GUID の表は使われない */ }
TEST_CASE("changing a referenced Volume Profile changes the scene digest") { /* 同じエンティティで、参照先の Profile の値だけを変える → digest が変わる */ }

// Tests/Runtime.Tests/Asset/AssetCacheTests.cpp（受け入れ条件 5 の部品）
TEST_CASE("rebuilding the world keeps loaded assets and does not load them again")
{
    // テスト用のアセットの種類で、参照するエンティティを全体送り直しで作り直しても、読み込み回数が 1 のまま。
    // 参照が 0 になっても、時計を 30 秒進めるまでは残る
}

// Tests/Runtime.Tests/Core/Hash64Tests.cpp（受け入れ条件 6。FR-EDT-02 で書いたもの）
TEST_CASE("hash64 and mix64 match the shared test vectors")
{
    for (const auto& vector : LoadSharedHashVectors("Protocol/hash64_vectors.json"))
    {
        CHECK(SDEngine::Hash64(vector.bytes) == vector.expected_hash64);
        CHECK(SDEngine::Mix64(vector.input) == vector.expected_mix64);
    }
}
```

```csharp
// Tests/Editor.Tests/Sync/Hash64Tests.cs（受け入れ条件 6。C++ と同じファイル。FR-ECS-06 で書いたもの）
[Fact]
public void Hash64_MatchesSharedVectors() { /* Protocol/hash64_vectors.json の全件 */ }

// Tests/Editor.Tests/Sync/SyncSessionTests.cs
[Fact]
public void Rejected_SchedulesFullResyncWithReasonRejected() { }
[Fact]
public void DigestCheck_IsSentEveryFiveSecondsOnlyWhileStoppedAndNotDragging() { }
[Fact]
public void ThreeFailuresInARow_StopAutomaticResync_AndShowCannotSync() { }

// Tests/Editor.UiTests/Sync/SyncIntegrationTests.cs（受け入れ条件 3、4、5）
[Fact]
public async Task CommandForUnknownGuid_IsRejected_AndTriggersFullResync() { }
[Fact]
public async Task CorruptedValue_IsFoundByDigest_AndFixedByFullResync()
{
    // Runtime.exe --null-render --fault corrupt=<guid>:localPosition で起動 → 次の確認で DigestMismatch →
    // 全体送り直し → 次の DigestResult が match
}
[Fact]
public async Task FullResync_DoesNotLoadTheSameAssetAgain()
{
    // Volume Profile を GUID で参照するシーンで接続 → 読み込みのログが 1 行 →
    // Manual の全体送り直し → SyncApplied のあとも、その GUID の読み込みのログは 1 行のまま
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 全体と差分でワールドが一致 | `FullVersusIncrementalTests` | doctest の結果（`Build/test-log.txt`） |
| 2. ack | `SyncReceiverTests` | doctest の結果 |
| 3. `rejected` から全体送り直し | `SyncIntegrationTests`（`--null-render`） | `Build/test-results.txt` の L2 の行。対話のデスクトップが無いときは理由付きの SKIP の行 |
| 4. digest のずれと復旧 | `SyncIntegrationTests`（`--fault corrupt`） | `Build/test-results.txt` の L2 の行 |
| 5. アセットの読み込み回数が増えない | `AssetCacheTests`（部品）と、`SyncIntegrationTests` の `FullResync_DoesNotLoadTheSameAssetAgain`（実際の Volume Profile とランタイムのカウンタ） | doctest の結果と `Build/test-results.txt` の L2 の行 |
| 6. ハッシュ関数の一致 | C++ と C# の `Hash64Tests`、`SceneDigestTests` | `Build/test-log.txt` |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 先に要るもの

- FR-ECS-06: `SceneDocument` とシーン YAML の読み書き。
- FR-EDT-03: 命令の適用、メッセージとイベントの送受信。
- FR-PRJ-05: GUID、`.meta` とアセットの表。
- FR-EDT-01: エディタとランタイムの接続。

### 実装で確かめること

- 数百エンティティでの digest の計算時間（上の手順 8）。測った値を記録する。
- 統合テストの待ち時間。digest の間隔はエディタ側の値なので、統合テストでは `SyncSession` の間隔を短くして待ち時間を減らす。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. hash64 は FNV-1a 64 を 1 バイトずつ回し、最後に mix64 を掛ける。digest に入れる値のバイト列は notes C §4.4 の `bytes(value)` の表に従い、GUID は 32 桁の表記（D-CNV-09）の順の 16 バイトにする。
2. 型情報のハッシュ（FR-EDT-02）も同じ hash64 を使う。
3. 受け入れ条件 5 は、表の順が GUID と .meta（FR-PRJ-05）と描画データの受け渡し（FR-ECS-04）のあとになった（D-PH-14）ので、この要件の中で、Volume の Profile を参照するシーンとランタイムの読み込みのカウンタで確かめる（おすすめの「後で足し、それまで未検証」は、D-PH-14 に合わせて取りやめた）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `Scene` の持ち主: `Scene` はコピーも移動もしない（FR-ECS-01 の実装）ので、Runtime.exe は `SceneHolder` で `std::unique_ptr<Scene>` を持ち、全体送りと停止の入れ替えは unique_ptr の持ち替えにする。ほかのコードは `Scene&` をフレームをまたいで持たない。
2. digest の対象に、参照している VolumeProfile と Material のドキュメントを入れる（21 3.4 節のとおり）。種類ごとに `DocumentDigestRegistry` に登録し、Material は Material を読む要件が足す。
3. digest の 64 bit は、FR-EDT-03 で足した `int64` で運ぶ（仮 ID D-ENG-70）。
