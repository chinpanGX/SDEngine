# FR-INS-02 コンポーネントの折りたたみヘッダと行

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節の「ヘルプ（?）」、S-02 と S-03 の図）、決定記録、[csharp-editor](../../rules/csharp-editor.md) から作った。FR-INS-01 の `InspectorViewModel` の `Components` の中身を作る。型情報から行を作る部分（`InspectorViewModelBuilder`、`ComponentInspectorViewModel`、`FieldViewModel`）は、型情報の書き出しと Inspector 生成（FR-EDT-02）で作る。ここでは、その `ComponentInspectorViewModel` に折りたたみヘッダの機能（有効チェック、ヘルプ、Reset / Remove）を足し、2 列の行の画面を作る。行の型ごとの部品は FR-INS-03。ほかの要件のクラスは、それぞれの作業の計画の名前で書いた（`UndoStack`、`SetFieldsCommand`（FR-EDT-08）、`SceneDocument`、`ComponentData`（FR-ECS-06））。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

要件の本文: コンポーネントごとの折りたたみヘッダ（有効チェック、ヘルプ、⋮ メニューの Reset / Remove）と、2 列のプロパティ行。ヘルプ（?）は、Unity のマニュアルの同名のページを既定のブラウザで開く。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Inspector/InspectorViewModelBuilder.cs`（FR-EDT-02 で作るものに足す） | `ComponentInspectorViewModel` | 1 つのコンポーネントの折りたたみヘッダ。足すもの: `DisplayName`、`IsExpanded`、`HasEnabledToggle` と `IsEnabled`、`ResetCommand`、`RemoveCommand`、`OpenHelpCommand`。行（`Fields`）は FR-EDT-02 の `FieldViewModel` の並び（左がラベル、右が値） |
| Editor.Core | `Inspector/RemoveComponentCommand.cs` | `RemoveComponentCommand` | Undo のコマンド（`IUndoableCommand`。FR-EDT-08）。コンポーネントを外し、Undo で同じ値のまま戻す。Reset は新しいコマンドを作らず、全フィールドを型情報の既定値にする `SetFieldsCommand` 1 つで行う（Undo 1 回）。ランタイムへは FR-EDT-03 の経路で `SetFields` と `RemoveComponent` / `AddComponent` を送る |
| Editor.Core | `Inspector/UnityManualLink.cs` | `UnityManualLink.GetUrl(componentType)` | ヘルプのページの URL を作る（形は「確認したいこと」の 1） |
| Editor.Core | `Platform/IExternalBrowser.cs` | `IExternalBrowser.Open(Uri)` | 既定のブラウザで開く窓口。テストでは開いた URL を覚えるだけの偽物に替える |
| Editor | `Platform/ShellBrowser.cs` | `ShellBrowser` | `Process.Start`（`UseShellExecute = true`）で URL を開く |
| Editor | `Panels/Inspector/ComponentHeader.xaml` | — | Expander の見た目。左から ▶/▼、有効チェック、名前。右に (?) と (⋮)。⋮ のメニューは Reset と Remove だけ（D-SCOPE-13 でコピー / ペーストは作らない） |

- ラベルの列の幅は、パネルの中の全コンポーネントでそろえる（S-02、S-03 の図の 2 列）。
- 有効チェックのあるコンポーネントの見分け方と、表示名の作り方は「確認したいこと」の 2、3。決まるまで、テストはその部分を含めない。

### 手順

1. `IExternalBrowser` と偽物を作る。
2. `ComponentInspectorViewModel` に足す機能のテストを先に書き（下の 1〜4）、実装する。Reset と Remove は Undo のコマンドとして実行する。
3. `ComponentHeader.xaml` を作り、FR-INS-01 の `InspectorPanel` の一覧に並べる。
4. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード（`Tests/Editor.Tests/Inspector/`）

```csharp
// Inspector/ComponentHeaderTests.cs
public class ComponentHeaderTests
{
    [Fact]
    public void Component_header_lists_one_row_per_visible_field_in_schema_order()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        Assert.Equal(["Type", "Color", "Intensity", "Shadows"], component.Fields.Select(field => field.Label));
        Assert.True(component.IsExpanded);
    }

    [Fact]
    public void Reset_restores_schema_defaults_and_is_one_undo_step()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        scene.SetField(entity, "Light", "intensity", 5.0f);
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        component.ResetCommand.Execute(null);
        Assert.Equal(1.0f, scene.GetField<float>(entity, "Light", "intensity"));   // 型情報の既定値
        undo.Undo();
        Assert.Equal(5.0f, scene.GetField<float>(entity, "Light", "intensity"));
    }

    [Fact]
    public void Remove_takes_the_component_off_and_undo_brings_back_the_same_values()
    {
        // Remove のあと HasComponent が false、Undo で true に戻り、フィールドの値も同じ
    }

    [Fact]
    public void Help_opens_the_unity_manual_page_in_the_default_browser()
    {
        var browser = new FakeBrowser();
        var component = InspectorFixture.ComponentOf("Light", browser);

        component.OpenHelpCommand.Execute(null);

        Assert.Equal(UnityManualLink.GetUrl("Light"), browser.OpenedUrls.Single());
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- `SchemaFixtures` は、FR-EDT-02 の `schema.json` と同じ形の小さな JSON をテストの中に書いたもの。FR-INS-03 のテストと共有する。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `ComponentHeaderTests`（行の並び、Reset、Remove、ヘルプ） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` のテスト名 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

- ヘルプで実際にブラウザが開くことは、偽物でなく `ShellBrowser` で 1 回試し、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- Remove の Undo で、コンポーネントの並び順が元の位置に戻るか。エディタのデータ（FR-ECS-06）がコンポーネントの順を持つなら、その位置に戻す。
- 折りたたみの状態（`IsExpanded`）は、選択を替えて戻したときに保つか。仕様書に無いので、まず保たない（作り直す）形で作り、困ったら報告する。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **ヘルプの URL の形。** 仕様書は「Unity のマニュアルの同名のページ」とだけ書く。案: `https://docs.unity3d.com/Manual/class-<型名>.html`（例: `class-Light.html`、`class-MeshRenderer.html`）をエディタの中の表で引き、表に無い型（Volume のオーバーライドなど）はマニュアルの検索ページを開く。型情報（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節の項目）には足さない。
2. **有効チェックを持つコンポーネントの見分け方。** 型情報の項目（21 の 3.4 節）に「有効」が無い。案: C++ のコンポーネントの `enabled` という名前の bool のフィールドを、行ではなくヘッダのチェックとして出す（Unity の Behaviour.enabled と同じ）。S-03 の図のとおり、Transform には付けない。
3. **コンポーネントとフィールドの表示名の作り方。** 案: 型名とフィールド名から Unity と同じ規則で作る（`MeshRenderer` → 「Mesh Renderer」、`spotAngle` → 「Spot Angle」。Unity の ObjectNames.NicifyVariableName と同じ）。D-CNV-06 の「名前は Unity と同じ」と合う。FR-INS-05 の UI 自動化の期待値も、この規則で作る。
4. **Transform の Remove。** 案: Unity と同じく Transform は外せない（⋮ の Remove を無効にする）。
