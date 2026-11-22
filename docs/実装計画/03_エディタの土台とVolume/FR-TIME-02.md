# FR-TIME-02 再生と停止

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、§3.1 の D-EDT-14、§3.2 の Q-PLAY-01、Q-PLAY-02（K-17-01 の補足）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「再生状態ごとの書き込み者（N-21-04、X-01）」「digest（N-21-03、X-13、X-17）」、D-ECS-09、D-TST-09、D-TST-10、決定記録（D-ENG-59）、規約から作った。FR-TIME-01 の `PlayController`、FR-ECS-06 のシーンのファイル（YAML）の読み込み、FR-EDT-14 の全体送りと入れ替え（`RebuildFromSceneYaml`）と `SyncSession` の上に作る。表の順（D-PH-14）では、FR-EDT-14 のあとにあるので、エディタからの停止の流れもこの要件で通す。

### 受け入れ条件（仕様書のまま）

1. 再生 → 停止のあと、ランタイムのワールドがエディタのデータと一致する（CPU テスト）。
2. 再生中に編集しなければ、再生前と一致する（Q-PLAY-02 の補足。§3.2）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/PlayController.cpp`（足す） | `SetState(Playing)`、`SetState(Stopped)` | 再生中は、「再生中だけ」のシステムが毎フレーム動く（D-EDT-14、D-ECS-09）。停止は、そのシステムを止めるだけで、ワールドを戻すのはエディタからの全体送り（Q-PLAY-01） |
| Scene | `Scene/WorldSwap.h/.cpp`（FR-EDT-14 で作ったもの） | `SDEngine::Scene::RebuildFromSceneYaml()` | 新しくは作らない。停止の CPU テストは、この関数をメッセージを通さずに呼ぶ |
| Editor.Core | `Playback/PlaybackViewModel.cs`（足す） | `StopCommand` | 停止は `SetPlayState(stopped)` を送り、続けて FR-EDT-14 の `SyncSession` に全体送り（きっかけ `PlayStop`。21 3.4 節）を頼む。エディタのデータは再生の影響を受けない（Q-PLAY-02）ので、そのまま送る。`IPlaybackControls`（FR-EDT-05）の再生のコマンドは、再生中に押すと `StopCommand` にする（S-01 に停止のボタンは無い） |
| Editor.Core | `Sync/WriterPolicy.cs` | `WriterPolicy` | 21 3.4 節の「再生状態ごとの書き込み者」の表を、状態ごとの判定にしたもの（例: Playing のときの `PlayObserved` はエディタのデータに書かない、digest は Stopped のときだけ）。FR-EDT-14 の `SyncSession` の digest の判定をこれに置き換える |

- 再生中の利用者の編集は、エディタのデータに入れ、ランタイムにも送る（X-01、Q-PLAY-02）。同じフィールドを編集とシステムが書いたら、フレームの中の順（命令の反映 → システム）で、システムが勝つ（N-21-04）。
- 停止の直後の digest の確認は、FR-EDT-14 の `SyncSession` が行う（「再生を止めた直後」。X-13）。

### 手順

1. 再生 → 停止の CPU テストを先に書く（下の 1、2）。「再生中だけ」のテスト用のシステム（Transform の位置を毎フレーム動かす）で、ワールドがエディタのデータからずれることを確かめてから、停止の入れ替えで一致に戻ることを確かめる。
2. 再生中の編集を含む場合のテストを書く（下の 3）。編集は、エディタのデータ（シーンのファイル（YAML））とワールドの両方に同じ変更を入れる（FR-EDT-03 の命令の反映の経路で入れる）。
3. `PlaybackViewModel` の `StopCommand` と `WriterPolicy` を作り、C# のテストを書く（下の 4）。
4. 停止の流れの統合テストを書く（下の 5）。`Runtime.exe --null-render` に `SyncSession` でつなぎ、再生 → 値の変更 → 停止 → 全体送り（`PlayStop`）→ digest の一致を確かめる。再生中のシステムの結果の代わりに、FR-EDT-14 の故障の注入（`--fault corrupt=<guid>:<field>`）でランタイムの値を変える。描いた結果を確かめないので `--null-render` のまま（D-TST-10）。
5. `Tests\RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/PlayStopTests.cpp
TEST_CASE("after play and stop without edits the world equals the scene before play")  // 受け入れ条件 2
{
    const std::string document = ReadSharedTestData("Scenes/ecs06_three_levels.scene");
    TestWorld world(document);                        // Scene、SystemRunner、PlayController をまとめたテストの道具
    world.Play();
    world.RunFrames(10);                              // 「再生中だけ」のテスト用のシステムが位置を動かす
    REQUIRE(SDEngine::Scene::WriteSceneYaml(world.GetScene()) != document);

    world.Stop();                                     // システムを止め、エディタのデータで入れ替える
    REQUIRE(SDEngine::Scene::RebuildFromSceneYaml(world.GetScene(), document).has_value());
    CHECK(SDEngine::Scene::WriteSceneYaml(world.GetScene()) == document);
}

TEST_CASE("after play and stop with an edit during play the world equals the edited editor data")  // 受け入れ条件 1
{
    // 再生中に EntityInfo の name を変える編集を、document とワールドの両方に入れる
    // 停止して document で入れ替えると、ワールド = 編集後の document（システムの結果だけが消える）
}

TEST_CASE("systems marked always keep running after stop")
{
    // 停止のあと、「常に」の Transform のシステムは動き、「再生中だけ」のシステムは動かない（D-ECS-09）
}
```

```csharp
// Tests/Editor.Tests/Playback/PlayStopTests.cs
[Fact]
public void Stop_SendsStoppedThenRequestsFullResyncWithPlayStop() { /* SetPlayState(stopped) のあとに PlayStop の全体送りの依頼 */ }

[Fact]
public void PlayButton_WhilePlaying_Stops() { /* IPlaybackControls の再生のコマンドが StopCommand になる */ }

[Theory]
[InlineData("Stopped", true)]
[InlineData("Playing", false)]
[InlineData("Paused", false)]
public void DigestCheck_IsAllowedOnlyWhenStopped(string state, bool allowed) { /* WriterPolicy（21 3.4 節の表） */ }

// 統合テスト Tests/Editor.UiTests/Playback/PlayStopIntegrationTests.cs（D-TST-09）
[Fact]
public async Task Stop_ResyncsTheRuntime_AndTheNextDigestMatches()
{
    // Runtime.exe --null-render --fault corrupt=<guid>:localPosition で起動 → 再生 → 停止 →
    // きっかけ PlayStop の全体送り → SyncApplied → 停止の直後の DigestResult が match
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 停止後にワールド = エディタのデータ | `PlayStopTests`（再生中の編集あり） | doctest の結果（`Build/test-log.txt`） |
| 2. 編集しなければ再生前と一致 | `PlayStopTests`（編集なし） | doctest の結果 |
| エディタの停止の流れと書き込み者の表 | C# の `PlayStopTests` | xUnit の結果（`Build/test-log.txt`） |
| 実際のランタイムを通した停止の全体送り | `PlayStopIntegrationTests`（`--null-render`。停止の直後の digest の一致。N-21-03） | `Build/test-results.txt` の L2 の行。対話のデスクトップが無いときは理由付きの SKIP の行 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 入れ替えのとき、古い `Scene` を捨てる処理が、描画中のフレームの参照（FR-ECS-04 の `RenderScene`）とぶつからないか。入れ替えはフレームの先頭で行い、描画データは入れ替えのあとに取り出す。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 編集中も動くシステムと再生中だけ動くシステムは、D-ECS-09 のとおり、`SystemDesc` の動く時の区別（「常に」と「再生中だけ」。既定は「再生中だけ」）で分ける。Transform と描画データの取り出しは「常に」。
2. 停止の全体送りは、表の順が FR-EDT-14 のあとになった（D-PH-14）ので、この要件で通す（おすすめの「FR-EDT-14 で通す」は、D-PH-14 に合わせて取りやめた）。入れ替えの関数 `RebuildFromSceneYaml` は FR-EDT-14 で作る。
