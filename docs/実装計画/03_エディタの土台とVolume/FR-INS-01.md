# FR-INS-01 Inspector のヘッダ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節の「複数選択のときの表示」「Tag と Layer の既定値」）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。Undo（FR-EDT-08）、エディタ側のデータ保持（FR-ECS-06。EntityInfo の手書きの窓口、D-ECS-08）の上に作る。ほかの要件のクラスは、それぞれの作業の計画の名前で書いた（`UndoStack`（FR-EDT-08）、`SceneDocument` と `EntityInfoView`（FR-ECS-06）、`SelectionService`（この要件で最小の形を作り、FR-EDT-10 が広げる））。名前が変わったら、そちらに合わせる。

**選択（`SelectionService`）の順番（D-PH-17）:** `SelectionService` は「Hierarchy・Scene View・Inspector の選択共有」（FR-EDT-10。表でこの要件より後ろ）が持つ部品だが、この要件が最初の使い手なので、ここで最小の形（`Set(ids, primary)`、`Selected`、`Primary`、`Changed`。同じ中身の `Set` では `Changed` を出さない）を作り、この要件の番で確かめ終える。表でこのあと、FR-EDT-10 より前にある Scene View（FR-SV-01、FR-SV-03、FR-SV-04）と Hierarchy（FR-HIE-01、FR-HIE-04）も、この最小の形の `Set` だけを使う（足し外しや範囲の選択は、それぞれの ViewModel が新しい並びを作って `Set` を呼ぶ）。FR-EDT-10 が `Add`、`Toggle`、`Clear`、主が外れたときの決まり、`SelectionPruner`、`SelectionSync` を足し、1 つの `SelectionService` を 3 つの画面で共有する。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト（1 つ選んだときと、2 つ以上選んだときの表示を含む）。

要件の本文: ヘッダは Active、名前、Static、Tag、Layer。Tag と Layer の既定値は 3.4 節。2 つ以上選んでいるときは「N 個のオブジェクトを選択中。複数の同時編集には対応しない」と出し、編集欄は出さない。

### 作るファイルとクラス

Editor.Core、Editor、Editor.Tests の中は、エディタの機能ごとのフォルダにし、名前空間もフォルダに合わせる（D-ENG-52）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Selection/SelectionService.cs`（最小の形。上の順番） | `SDEngine.Editor.Core.Selection.SelectionService` | 選ばれている `EntityId` の並びと主の選択。`Set(ids, primary)`、`Selected`、`Primary`、`Changed`（中身が変わったときだけ 1 回）。FR-EDT-10 がこの上に足す |
| Editor.Core | `Inspector/InspectorViewModel.cs` | `SDEngine.Editor.Core.Inspector.InspectorViewModel` | コンストラクタは `InspectorViewModel(SceneDocument scene, SelectionService selection, UndoStack undo, SchemaDocument schema)`（`schema` は FR-EDT-02 の `SchemaDocument`。コンポーネントの一覧を `InspectorViewModelBuilder` で作るのに使う）。`TargetId`（1 つ選んでいるときのエンティティ。それ以外は null。FR-EDT-10 のテストが使う）。選択を見て中身を切り替える。1 つ: `Header` とコンポーネントの一覧（FR-INS-02）。2 つ以上: `IsMultiSelection` が true、`MultiSelectionMessage` に上の文（N は選んだ数）、`Header` は null、`Components` は空。0 個: 何も出さない |
| Editor.Core | `Inspector/EntityHeaderViewModel.cs` | `EntityHeaderViewModel` | EntityInfo の窓口 `EntityInfoView`（FR-ECS-06）を通して `IsActive`、`Name`、`IsStatic`、`Tag`、`Layer` を読み書きする。変更はすべて Undo のコマンド（FR-EDT-08 の `SetFieldsCommand` を `UndoStack` で実行）で行い、ランタイムへの送信は FR-EDT-03 の経路に任せる。名前はテキストの確定（Enter かフォーカスが外れたとき）で Undo 1 回（Q-EDT-12） |
| Editor.Core | `Inspector/TagLayerDefaults.cs` | `TagLayerDefaults` | 固定の一覧（D-SCOPE-13、Q-PLC-04）。Tag: Untagged、Respawn、Finish、EditorOnly、MainCamera、Player、GameController。Layer: 0 Default、1 TransparentFX、2 Ignore Raycast、4 Water、5 UI（ほかは空き）。`NamedLayers` は名前のある 5 つだけ。LayerMask の選び方（Nothing、Everything、Layer ごとのチェック）でも同じ表を使う |
| Editor | `Inspector/InspectorPanel.xaml(.cs)` | `InspectorPanel` | ヘッダの部品（Active のチェック、名前の欄、Static のチェック、Tag と Layer のコンボ）。Layer のコンボには名前のある 5 つだけを出す（Unity と同じ）。2 つ以上のときは文だけを出す。パネルは C# の属性で登録する（FR-EDT-11） |

- Static は保存と表示だけ（Q-PLC-05）。ほかの処理からは読まない。
- ランタイムが止まっていても、ヘッダの編集と Undo はできる（U-12。仕様書 3.3 節）。
- 新しいエンティティの Tag と Layer の初期値（Untagged、Default）は、EntityInfo の C++ のフィールドの初期値から型情報で決まる（FR-INS-03 の既定値の決まり）。

### 手順

1. `TagLayerDefaults` を作り、一覧が仕様書 3.4 節と完全一致するテストを先に書く（下の 4）。
2. 最小の `SelectionService` を作る。FR-EDT-10 の `SelectionServiceTests` の 1 と 2（`Set` で置き換わり `Changed` が 1 回、同じ中身では出ない）を、この要件で先に書く。
3. `EntityHeaderViewModel` のテストを先に書き（下の 3）、実装する。
4. `InspectorViewModel` の選択の切り替えのテストを先に書き（下の 1、2）、実装する。
5. `InspectorPanel` を作り、ViewModel につなぐ。名前の欄は、Enter とフォーカスが外れたときだけ確定する。
6. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード（`Tests/Editor.Tests/Inspector/`）

```csharp
// Inspector/InspectorHeaderTests.cs
public class InspectorHeaderTests
{
    [Fact]
    public void One_selected_entity_shows_the_header_fields()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();   // schema はリポジトリの schema.json
        var light = scene.CreateEntity("Directional Light");      // FR-ECS-06 のエディタのデータ
        var inspector = new InspectorViewModel(scene, selection, undo, schema);

        selection.Set([light.Id], light.Id);

        Assert.False(inspector.IsMultiSelection);
        Assert.Equal(light.Id, inspector.TargetId);
        Assert.NotNull(inspector.Header);
        Assert.Equal("Directional Light", inspector.Header!.Name);
        Assert.True(inspector.Header.IsActive);
        Assert.False(inspector.Header.IsStatic);
        Assert.Equal("Untagged", inspector.Header.Tag);
        Assert.Equal("Default", inspector.Header.Layer.Name);
    }

    [Fact]
    public void Two_selected_entities_show_only_the_message()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();   // schema はリポジトリの schema.json
        var inspector = new InspectorViewModel(scene, selection, undo, schema);

        var a = scene.CreateEntity("A");
        selection.Set([a.Id, scene.CreateEntity("B").Id], a.Id);

        Assert.True(inspector.IsMultiSelection);
        Assert.Equal("2 個のオブジェクトを選択中。複数の同時編集には対応しない", inspector.MultiSelectionMessage);
        Assert.Null(inspector.Header);
        Assert.Empty(inspector.Components);
    }

    [Fact]
    public void Renaming_is_one_undo_step_after_commit()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();   // schema はリポジトリの schema.json
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.EditName("Floor");   // 入力中は確定しない
        inspector.Header.CommitName();         // Enter かフォーカスが外れたとき

        Assert.Equal("Floor", scene.GetEntityInfo(entity).Name);
        undo.Undo();
        Assert.Equal("Cube", scene.GetEntityInfo(entity).Name);
    }

    [Fact]
    public void Tag_and_layer_lists_are_the_unity_defaults()
    {
        Assert.Equal(["Untagged", "Respawn", "Finish", "EditorOnly", "MainCamera", "Player", "GameController"],
                     TagLayerDefaults.Tags);
        Assert.Equal([(0, "Default"), (1, "TransparentFX"), (2, "Ignore Raycast"), (4, "Water"), (5, "UI")],
                     TagLayerDefaults.NamedLayers.Select(layer => (layer.Index, layer.Name)));
    }

    [Fact]
    public void Layer_choices_are_only_the_five_named_layers()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();   // schema はリポジトリの schema.json
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        Assert.Equal(["Default", "TransparentFX", "Ignore Raycast", "Water", "UI"],
                     inspector.Header!.LayerChoices.Select(layer => layer.Name));
    }
}
```

- Active、Static、Tag、Layer も、名前と同じく「変える → Undo で戻る」のテストを 1 つずつ置く。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト（1 つと 2 つ以上） | `InspectorHeaderTests`（xUnit） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` のテスト名 |
| Tag と Layer の既定値（3.4 節） | `Tag_and_layer_lists_are_the_unity_defaults`、`Layer_choices_are_only_the_five_named_layers` | 同上 |
| （規約）警告 0 | `TreatWarningsAsErrors` で C# のビルドが通る（`RunTests.bat` の L0） | `Build/test-results.txt` |

- 実際の画面でヘッダが出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- 名前の欄の確定を、WPF のバインド（`UpdateSourceTrigger=LostFocus`）と Enter のキーの割り当てで ViewModel に 1 回だけ伝えられるか。Enter のあとにフォーカスが外れて 2 回確定しないこと。
- 選択が変わったときに、入力中の名前を確定してから切り替えるか、捨てるか。Unity と同じく確定する動きで進め、Undo が 1 回だけ積まれることをテストで確かめる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Editor.Core、Editor、Editor.Tests の中は機能ごとのフォルダ（`Undo/`、`Selection/`、`Data/`、`Schema/`、`Inspector/`、`Project/`、`Console/`、`SceneView/`、`Debugger/`、`Registration/` など）にし、名前空間（`SDEngine.Editor.Core.Inspector` など）とテストのフォルダもそろえる（D-ENG-52 の (6) と同じ）。
2. Layer のコンボには、名前のある 5 つだけを出す（Unity と同じ）。
3. `InspectorViewModel` のコンストラクタ（2026-11-23）: `(SceneDocument scene, SelectionService selection, UndoStack undo, SchemaDocument schema)` にそろえる（FR-EDT-10 のテストも同じ形に直した）。実装済みのコード（impl/03）にはまだ `InspectorViewModel` が無く（FR-EDT-02 は `InspectorViewModelBuilder` まで）、合わせる先は無い。型情報は `SceneDocument` が持たない（FR-ECS-06 の `SceneYaml.Write(scene, schema)` と同じく別に渡す）ので、4 つ目の引数にする。
