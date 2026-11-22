# FR-TOON-06 ポーズの編集と保存

| 項目 | 内容 |
|---|---|
| まとまり | [07 セルルック・スキニング・アニメーション](../07_セルルック・スキニング・アニメーション.md) |
| 仕様書 | [16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) |
| 詳しさ | 詳細（D-PH-13） |

仕様書の要件と受け入れ条件（[16_セルルックとスキニング](../../仕様書/キャラクター/16_セルルックとスキニング.md) §2、§4 のボーンのポーズ付け）、D-TOON-05（ポーズはボーンの Transform としてシーンに保存する）、D-TOON-10（エンティティを作るのも保存するのもエディタ）、D-EDT-03、D-ENG-59（シーンは Unity と同じ YAML）、D-SCOPE-13（ボーンは Hierarchy から選ぶ）、D-SCOPE-10（Prefab は持たない）、D-CNV-09（GUID の表記）、D-TST-04（シリアライズの往復は完全一致）、D-TST-10、[csharp-editor](../../rules/csharp-editor.md) から作った。名前は「全編集操作の Undo / Redo」（FR-EDT-08）、「シーンの保存と読み込み」（FR-EDT-09）、「移動・回転・拡大ギズモ」（FR-SV-05）、「Hierarchy のツリー表示と複数選択」（FR-HIE-01）、「エディタ側のデータ保持」（FR-ECS-06）に合わせた。

### 受け入れ条件（仕様書のまま）

保存 → 読み込みでポーズが一致する。Undo できる

### 作るファイルとクラス

この要件は、すでにある仕組みを VRM のエンティティでつなぎ、確かめるのが中心。新しく作るものは少ない。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/VrmNodeReference.h`（FR-TOON-05 で作ったもの） | `SDEngine::Scene::VrmNodeReference` | 型情報に登録してある（FR-ECS-05）。シーンのファイル（D-ENG-59 の YAML）では、ほかのコンポーネントと同じく別のドキュメント（クラス ID は `Script` = 114。D-ENG-59 (A)）として書かれる。足すものは無く、往復のテストで確かめる |
| Scene | `Scene/Vrm/VrmSkinBinder.cpp`（FR-TOON-05 で作ったもの。足す） | `BindVrmSkin()` | シーン全体の送り直し（停止、接続し直し。FR-EDT-14）と、シーンの読み込みで受け取ったエンティティでも、`VrmNodeReference` からメッシュと skin を結び直す。ボーンのエンティティはふつうのエンティティとして Transform ごと受け取る。ランタイムはシーンを書かない（D-TOON-10） |
| Editor.Core | `Scene/SceneSerializer.cs`（FR-EDT-09。足すものは無い） | — | VRM から作ったエンティティを、ふつうのエンティティとして Transform ごと全部書く（D-TOON-05、D-TOON-10）。`SkinnedMeshRenderer` の `bones` はエンティティ参照（`{fileID: <ID>}`。D-ENG-62 (4)）として書かれる |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs`（FR-HIE-01。足すものは無い） | — | ボーンのエンティティは、VRM の根の下のツリーに、ほかのエンティティと同じく並ぶ（§4 の図）。選択も同じ |
| Editor.Core | `SceneView/GizmoSession.cs`（FR-SV-05。足すものは無い） | — | ボーンを選んで回転ギズモ（E）でドラッグしたとき、1 回のドラッグを 1 回の Undo にする（`UndoTransaction`。FR-EDT-08） |
| テスト | `Tests/Editor.Tests/Scene/PoseSerializationTests.cs` | — | 下のテストコード 1 |
| テスト | `Tests/Editor.Tests/Hierarchy/BonePoseUndoTests.cs` | — | 下のテストコード 2 |
| テスト | `Tests/Runtime.Tests/Scene/VrmSkinBinderTests.cpp` | — | 下のテストコード 3 |
| 統合テスト | ポーズの保存とランタイムでの結び直し | xUnit | 下のテストコード 4。GPU と Debug Layer を有効にして Runtime.exe を起動する（D-TST-10。GPU が無ければ理由を付けて SKIP） |
| テスト用データ | `Tests/Data/Toon/posed_vrm.scene` | — | 同梱のモデルを置き、いくつかのボーンを回したシーン（往復のテストの入力）。`test_skinning_pose.scene`（FR-TOON-05）をそのまま使えるなら作らない |

- ボーンを Scene View に表示してクリックで選ぶ機能は作らない（D-SCOPE-13）。
- ポーズが変わったら、スキニング（FR-TOON-05）の `SkinningPoseSystem` が変形し直す。

### 手順

1. テスト 1〜3 を先に書き、失敗するもの（足りないもの）を確かめる。今ある仕組みだけで通るテストは、そのまま通ることを確かめる。
2. `BindVrmSkin()` を、シーン全体の送り直しとシーンの読み込みの両方から呼ばれるようにする（テスト 3）。
3. ボーンの選択と回転ギズモの Undo を確かめる（テスト 2）。足りないものがあれば足す。
4. 統合テスト（テスト 4）を作って通す。
5. `RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Scene/PoseSerializationTests.cs（受け入れ条件「保存 → 読み込みでポーズが一致する」。L1）
[Fact]
public void Bone_poses_round_trip_through_the_scene_file_exactly()
{
    var scene = SceneFixtures.LoadFromTestData("Scenes/test_skinning_pose.scene");
    var path = TempPath("posed.scene");
    SceneSerializer.Write(scene, path);
    var loaded = SceneSerializer.Read(path);
    foreach (var bone in scene.Entities.Where(e => e.Has("VrmNodeReference")))
    {
        var other = loaded.Find(bone.Id);
        Assert.Equal(bone.Transform().LocalRotation, other.Transform().LocalRotation);  // 完全一致（D-TST-04）
        Assert.Equal(bone.Transform().LocalPosition, other.Transform().LocalPosition);
        Assert.Equal(bone.Get("VrmNodeReference"), other.Get("VrmNodeReference"));
    }
    Assert.Equal(File.ReadAllBytes(TestDataPath("Scenes/test_skinning_pose.scene")), File.ReadAllBytes(path));  // バイト列も一致
}

// Tests/Editor.Tests/Hierarchy/BonePoseUndoTests.cs（受け入れ条件「Undo できる」。L1）
[Fact]
public void Rotating_a_bone_with_the_gizmo_is_one_undo_and_sends_the_restored_value()
{
    var channel = new FakeRuntimeChannel(connected: true);
    var editor = EditorFixture.WithScene("Scenes/test_skinning_pose.scene", channel);
    var bone = editor.Hierarchy.SelectByName("LeftUpperArm");
    var before = bone.Transform().LocalRotation;
    editor.Gizmo.Drag(GizmoTool.Rotate, steps: 5);      // GizmoBegin → GizmoUpdate × 5 → GizmoEnd
    Assert.NotEqual(before, bone.Transform().LocalRotation);
    editor.Undo.Undo();
    Assert.Equal(before, bone.Transform().LocalRotation);
    Assert.Equal(before, channel.LastSent<SetFields>().Value("m_LocalRotation"));  // ランタイムへの戻しのメッセージ
}
```

```cpp
// Tests/Runtime.Tests/Scene/VrmSkinBinderTests.cpp（L1）
TEST_CASE("entities loaded from a scene file are bound to the VRM skin without creating entities")
{
    // test_skinning_pose.scene を LoadSceneYaml で読み、BindVrmSkin のあと、
    // エンティティの数が読み込み前と同じ（ランタイムは作らない）、SkinBinding のボーンのハンドルが bones の並びと一致
}
```

```csharp
// 統合テスト（L2。D-TST-10）
[Fact]
public void Saved_pose_is_restored_in_the_runtime_after_loading()
{
    // エディタでボーンを回したシーンを保存して読み込み直し、ランタイムに全体送りする。
    // ランタイムの DumpWorld（FR-ECS-06 の WriteSceneYaml）で、全ボーンの Transform がエディタの値と一致し、
    // メッシュに SkinBinding が付いている
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 保存 → 読み込みでポーズが一致する | `PoseSerializationTests`: エディタでボーンにポーズを付けたシーンを保存して読み込み、全ボーンの Transform を比べる（L1。C# の xUnit。シリアライズの往復は完全一致。D-TST-04）。統合テスト: 読み込んだシーンをランタイムに送り、メッシュと skin が結び直されて、ランタイム側のボーンの Transform も一致することを比べる（L2） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行と統合テストの行、`Build/test-log.txt` |
| Undo できる | `BonePoseUndoTests`: ViewModel テストで、回転の変更 → Undo で元の Transform に戻り、ランタイムへ戻しのメッセージが出ることを確かめる（L1） | `Build/test-results.txt` の「L1 C# unit tests (xUnit)」の行 |
| （補助）ランタイムはエンティティを作らない | `VrmSkinBinderTests`（L1） | `Build/test-results.txt` の「L1 C++ unit tests (doctest)」の行 |

### 先に要るもの

- スキニング（glTF の skin 変形）（FR-TOON-05）
- 移動・回転・拡大ギズモ（FR-SV-05）、Hierarchy のツリー表示と複数選択（FR-HIE-01）
- 全編集操作の Undo / Redo（FR-EDT-08）、エディタ側のデータ保持（FR-ECS-06）、シーンの保存と読み込み（FR-EDT-09）
- モデルのドラッグ配置（FR-PLC-02。VRM のエンティティを作る道筋）

### 実装で確かめること

- `SkinnedMeshRenderer` の `bones`（エンティティ参照の並び）が、エディタの型情報からの自動表示（FR-INS-03）とシーンの保存（FR-EDT-09）で、エンティティ参照の配列として扱えること。扱えなければ、配列のフィールドの扱いを足す前に報告する。
- ボーンの数が多い VRM で、Hierarchy の展開と選択が固まらないこと（Hierarchy のツリー表示と複数選択（FR-HIE-01）の大きな階層のテストデータに VRM のボーンの木がある）。
- `EditorFixture`、`SceneFixtures` が 03 のテストの共通部品に無ければ、`Tests/Editor.Tests/Fakes/` の既存の偽物（`FakeRuntimeChannel` など）を組み合わせて、このテストの中で作る。

### 確認したいこと

なし（2026-11-22 の確認したことは、下の決めたことに移してある）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. VRM をシーンに置いたときの保存の形: VRM のアセットの GUID と glTF のノードの番号をボーンのエンティティに持たせ、ボーンのエンティティはふつうのエンティティとして Transform ごと全部書く（Unity の Prefab を展開した形に近く、読み込みが単純）。エンティティを作るのも保存するのもエディタで、ランタイムはメッシュと skin を結び直すだけ（D-TOON-10）。
