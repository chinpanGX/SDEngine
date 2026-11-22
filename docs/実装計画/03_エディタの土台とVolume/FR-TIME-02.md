# FR-TIME-02 再生と停止

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、§3.1 の D-EDT-14、§3.2 の Q-PLAY-01、Q-PLAY-02（K-17-01 の補足）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「再生状態ごとの書き込み者（N-21-04、X-01）」「digest（N-21-03、X-13、X-17）」、規約から作った。FR-TIME-01 の `PlayController`、FR-ECS-06 のシーン JSON の読み込みの上に作る。

### 受け入れ条件（仕様書のまま）

1. 再生 → 停止のあと、ランタイムのワールドがエディタのデータと一致する（CPU テスト）。
2. 再生中に編集しなければ、再生前と一致する（Q-PLAY-02 の補足。§3.2）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/PlayController.cpp`（足す） | `SetState(Playing)`、`SetState(Stopped)` | 再生中は、再生中だけ動くシステムが毎フレーム動く（D-EDT-14）。停止は、システムを止めるだけで、ワールドを戻すのはエディタからの全体送り（Q-PLAY-01） |
| Scene | `Scene/WorldSwap.h/.cpp` | `SDEngine::Scene::RebuildFromSceneJson()` | ステージング用の `Scene` をシーン JSON から作り、成功したら今の `Scene` と入れ替える。失敗したら今のワールドを残す。全体送り直し（FR-EDT-14）の入れ替えも、この関数を使う |
| Editor.Core | `Playback/PlaybackViewModel.cs`（足す） | `PlayCommand`、`StopCommand` | 停止は `SetPlayState(stopped)` を送り、続けて全体送り（きっかけ `PlayStop`。21 3.4 節）を頼む。エディタのデータは再生の影響を受けない（Q-PLAY-02）ので、そのまま送る |
| Editor.Core | `Sync/WriterPolicy.cs` | `WriterPolicy` | 21 3.4 節の「再生状態ごとの書き込み者」の表を、状態ごとの判定にしたもの（例: Playing のときの `PlayObserved` はエディタのデータに書かない、digest は Stopped のときだけ） |

- 再生中の利用者の編集は、エディタのデータに入れ、ランタイムにも送る（X-01、Q-PLAY-02）。同じフィールドを編集とシステムが書いたら、フレームの中の順（命令の反映 → システム）で、システムが勝つ（N-21-04）。
- 停止の全体送り直しのメッセージの流れ（`SyncBegin` から `SyncApplied` まで）は FR-EDT-14 で作る。この要件の CPU テストは、同じ入れ替えの関数を、メッセージを通さずに呼ぶ。

### 手順

1. `RebuildFromSceneJson` を作り、失敗したとき今のワールドが残るテストを先に書く。
2. 再生 → 停止の CPU テストを書く（下の 1、2）。再生中だけ動くテスト用のシステム（Transform の位置を毎フレーム動かす）で、ワールドがエディタのデータからずれることを確かめてから、停止の入れ替えで一致に戻ることを確かめる。
3. 再生中の編集を含む場合のテストを書く（下の 3）。編集は、エディタのデータ（シーン JSON）とワールドの両方に同じ変更を入れる（命令の経路は FR-EDT-03 で作るので、ここでは `ComponentRegistry` で直接入れる）。
4. `PlaybackViewModel` の `StopCommand` と `WriterPolicy` を作り、C# のテストを書く（下の 4）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/PlayStopTests.cpp
TEST_CASE("after play and stop without edits the world equals the scene before play")  // 受け入れ条件 2
{
    const std::string document = ReadSharedTestData("Scenes/ecs06_three_levels.scene.json");
    TestWorld world(document);                        // Scene、SystemRunner、PlayController をまとめたテストの道具
    world.Play();
    world.RunFrames(10);                              // 再生中だけ動くテスト用のシステムが位置を動かす
    REQUIRE(JsonOf(world.GetScene()) != nlohmann::json::parse(document));

    world.Stop();                                     // システムを止め、エディタのデータで入れ替える
    REQUIRE(SDEngine::Scene::RebuildFromSceneJson(world.GetScene(), document).has_value());
    CHECK(JsonOf(world.GetScene()) == nlohmann::json::parse(document));
}

TEST_CASE("after play and stop with an edit during play the world equals the edited editor data")  // 受け入れ条件 1
{
    // 再生中に EntityInfo の name を変える編集を、document とワールドの両方に入れる
    // 停止して document で入れ替えると、ワールド = 編集後の document（システムの結果だけが消える）
}

TEST_CASE("a failed rebuild keeps the current world")
{
    // 壊れた JSON で RebuildFromSceneJson を呼ぶと Result が失敗で、エンティティ数も値も変わらない
}
```

```csharp
// Tests/Editor.Tests/Playback/PlayStopTests.cs
[Fact]
public void Stop_SendsStoppedThenRequestsFullResyncWithPlayStop() { /* SetPlayState(stopped) のあとに PlayStop の全体送りの依頼 */ }

[Theory]
[InlineData("Stopped", true)]
[InlineData("Playing", false)]
[InlineData("Paused", false)]
public void DigestCheck_IsAllowedOnlyWhenStopped(string state, bool allowed) { /* WriterPolicy（21 3.4 節の表） */ }
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 停止後にワールド = エディタのデータ | `PlayStopTests`（再生中の編集あり） | doctest の結果（`Build/test-log.txt`） |
| 2. 編集しなければ再生前と一致 | `PlayStopTests`（編集なし） | doctest の結果 |
| エディタの停止の流れと書き込み者の表 | C# の `PlayStopTests` | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

- 実際のランタイムを通した停止の全体送りは、FR-EDT-14 の統合テストで、digest の一致として確かめる（停止の直後にも digest を確かめる。N-21-03）。

### 実装で確かめること

- 入れ替えのとき、古い `Scene` を捨てる処理が、描画中のフレームの参照（FR-ECS-04 以降）とぶつからないか。この時点では描画データを取り出していないので、入れ替えはフレームの先頭で行う。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **編集中も動くシステムと、再生中だけ動くシステムの分け方。** D-EDT-14 は「再生中はシステムが毎フレーム動く」、21 3.4 節の表は Stopped で「ランタイムのシステムの結果は動かない」と書くが、Transform の計算（FR-ECS-02）と描画データの取り出し（FR-ECS-04）は編集中も動かないと、編集が画面に出ない。システムごとの印の決まりが仕様書に無い。おすすめ: システムの登録（FR-ECS-03 の `SystemDesc`）に「常に動く / 再生中だけ動く」を持たせ、既定は「再生中だけ」。Transform と描画データの取り出しは「常に動く」にする。
2. **停止の全体送りを、この要件で通すか。** 全体送りのメッセージ（FR-EDT-14）は、まとまりの表でこの要件より後にある。おすすめ: この要件は CPU テスト（上の `RebuildFromSceneJson`）までにし、エディタからの停止の流れは FR-EDT-14 で通す。
