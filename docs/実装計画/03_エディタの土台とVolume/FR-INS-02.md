# FR-INS-02 コンポーネントの折りたたみヘッダと行

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、3.4 節の「ヘルプ（?）」、S-02 と S-03 の図）、決定記録（D-EDT-17 の (5)）、[csharp-editor](../../rules/csharp-editor.md) から作った。FR-INS-01 の `InspectorViewModel` の `Components` の中身を作る。型情報から行を作る部分（`InspectorViewModelBuilder`、`ComponentInspectorViewModel`、`FieldViewModel`）は、型情報の書き出しと Inspector 生成（FR-EDT-02）で作る。ここでは、その `ComponentInspectorViewModel` に折りたたみヘッダの機能（有効チェック、ヘルプ、Reset / Remove）と表示名を足し、2 列の行の画面を作る。行の型ごとの部品は FR-INS-03。ほかの要件のクラスは、それぞれの作業の計画の名前で書いた（`UndoStack`、`SetFieldsCommand`（FR-EDT-08）、`SceneDocument`、`ComponentData`（FR-ECS-06））。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

要件の本文: コンポーネントごとの折りたたみヘッダ（有効チェック、ヘルプ、⋮ メニューの Reset / Remove）と、2 列のプロパティ行。ヘルプ（?）は、Unity のマニュアルの同名のページを既定のブラウザで開く。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Inspector/InspectorViewModelBuilder.cs`（FR-EDT-02 で作るものに足す） | `ComponentInspectorViewModel` | 1 つのコンポーネントの折りたたみヘッダ。足すもの: `DisplayName`、`IsExpanded`、`HasEnabledToggle` と `IsEnabled`、`ResetCommand`、`RemoveCommand`、`OpenHelpCommand`、`Rows`（画面に出す行の並び。下の行）。実装済みの `Fields`（型情報の全フィールドの `FieldViewModel`。`enabled` も含む）と `Field(name)` は今のまま残し、変えない |
| Editor.Core | `Inspector/Rows/InspectorRowViewModel.cs`、`Inspector/Rows/FieldRowViewModel.cs` | `InspectorRowViewModel`（抽象。`Label`、`IsVisible`）、`FieldRowViewModel`（`InspectorRowViewModel` の派生） | 2 列の行（左がラベル、右が値）。`FieldRowViewModel` は実装済みの `FieldViewModel` を 1 つ持ち（`Field`。包む形。`FieldViewModel` は `sealed` のまま継がない）、`Name`、`Label`（`DisplayNames.Nicify(Name)`）、`IsVisible`、`IsEnabled` を `Field` から読む。`Rows` は `Fields` から `enabled` を除いた順に `FieldRowViewModel` を並べる。型ごとの部品（`FieldRowViewModel` の派生）と見出しの行は、型情報からの自動表示（FR-INS-03）で足す（D-PH-17 の形。この要件は、型によらない `FieldRowViewModel` で確かめ終える） |
| Editor.Core | 同上 | 有効チェック | 型情報に `enabled` という名前の bool のフィールドがあれば、行を作らず、ヘッダのチェック（`HasEnabledToggle`、`IsEnabled`）として出す（D-EDT-17 の (5)。Unity の Behaviour.enabled と同じ）。切り替えは `enabled` の `SetFieldsCommand` 1 つ（Undo 1 回）。Transform には `enabled` を持たせない（S-03） |
| Editor.Core | `Inspector/DisplayNames.cs` | `DisplayNames.Nicify(name)` | コンポーネントの型名とフィールド名から表示名を作る。Unity の ObjectNames.NicifyVariableName と同じ規則（先頭の `m_`、`_`、大文字の前の `k` を取り、大文字の前に空白を入れ、先頭を大文字にする）。`MeshRenderer` →「Mesh Renderer」、`spotAngle` →「Spot Angle」（D-EDT-17 の (5)、D-CNV-06）。型情報には表示名を足さない |
| Editor.Core | `Inspector/RemoveComponentCommand.cs` | `RemoveComponentCommand` | Undo のコマンド（`IUndoableCommand`。FR-EDT-08）。コンポーネントを外し、Undo で同じ値のまま元の位置に戻す。Reset は新しいコマンドを作らず、全フィールドを型情報の既定値にする `SetFieldsCommand` 1 つで行う（Undo 1 回）。ランタイムへは FR-EDT-03 の経路で `SetFields` と `RemoveComponent` / `AddComponent` を送る |
| Editor.Core | `Inspector/UnityManualLink.cs` | `UnityManualLink.GetUrl(componentType)` | ヘルプのページの URL をエディタの中の表で引く（D-EDT-17 の (5)）。表の形は `https://docs.unity3d.com/Manual/class-<型名>.html`（例: `class-Light.html`、`class-MeshRenderer.html`）。表に無い型（Unity に無いコンポーネントや Volume のオーバーライドなど、マニュアルのページが無い型）は `null` を返し、`OpenHelpCommand.CanExecute` を false にして (?) を無効にする（25_Inspector 3.6 節の (5)、S-02 の注。D-PH-15） |
| Editor.Core | `Platform/IExternalBrowser.cs` | `IExternalBrowser.Open(Uri)` | 既定のブラウザで開く窓口。テストでは開いた URL を覚えるだけの偽物に替える |
| Editor | `Platform/ShellBrowser.cs` | `ShellBrowser` | `Process.Start`（`UseShellExecute = true`）で URL を開く |
| Editor | `Inspector/ComponentHeader.xaml` | — | Expander の見た目。左から開閉の印、有効チェック（`HasEnabledToggle` のときだけ）、名前。右に (?) と (⋮)。⋮ のメニューは Reset と Remove だけ（D-SCOPE-13 でコピー / ペーストは作らない）。Transform の Remove は無効にする |

- ラベルの列の幅は、パネルの中の全コンポーネントでそろえる（S-02、S-03 の図の 2 列）。
- Transform は Unity と同じく外せない（`RemoveCommand.CanExecute` が false。⋮ の Remove を無効にする）。

### 手順

1. `IExternalBrowser` と偽物を作る。
2. `DisplayNames.Nicify` のテストを先に書き（下の 5）、実装する。
3. `ComponentInspectorViewModel` に足す機能のテストを先に書き（下の 1〜4、6、7）、実装する。Reset、Remove、有効チェックは Undo のコマンドとして実行する。
4. `ComponentHeader.xaml` を作り、FR-INS-01 の `InspectorPanel` の一覧に並べる。
5. `Tests\RunTests.bat` を Debug と Release で回す。

### テストコード（`Tests/Editor.Tests/Inspector/`）

```csharp
// Inspector/ComponentHeaderTests.cs
public class ComponentHeaderTests
{
    [Fact]   // 1
    public void Component_header_lists_one_row_per_visible_field_in_schema_order()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);   // enabled を含む
        var entity = scene.CreateEntityWith("Light");
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        Assert.Equal("Light", component.DisplayName);
        Assert.Equal(["Type", "Color", "Intensity", "Shadow Type"], component.Rows.Select(row => row.Label));   // shadowType の Nicify（FR-INS-05）
        Assert.True(component.IsExpanded);
    }

    [Fact]   // 2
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

    [Fact]   // 3
    public void Remove_takes_the_component_off_and_undo_brings_back_the_same_values()
    {
        // Remove のあと HasComponent が false、Undo で true に戻り、フィールドの値と並びの位置も同じ
    }

    [Fact]   // 4
    public void Help_opens_the_unity_manual_page_in_the_default_browser()
    {
        var browser = new FakeBrowser();
        var component = InspectorFixture.ComponentOf("Light", browser);

        component.OpenHelpCommand.Execute(null);

        Assert.Equal(new Uri("https://docs.unity3d.com/Manual/class-Light.html"), browser.OpenedUrls.Single());
        // 表に無い型（DummyOverrideA など）は GetUrl が null で、OpenHelpCommand.CanExecute が false（別のテストで確かめる）
    }

    [Theory] // 5
    [InlineData("MeshRenderer", "Mesh Renderer")]
    [InlineData("spotAngle", "Spot Angle")]
    [InlineData("fieldOfView", "Field Of View")]
    [InlineData("m_Intensity", "Intensity")]
    public void Display_names_follow_unity_nicify_rules(string name, string expected) =>
        Assert.Equal(expected, DisplayNames.Nicify(name));

    [Fact]   // 6
    public void Enabled_field_becomes_the_header_toggle_and_is_one_undo_step()
    {
        var (scene, undo) = InspectorFixture.CreateWithSchema(SchemaFixtures.LightLike);
        var entity = scene.CreateEntityWith("Light");
        var component = InspectorFixture.ComponentOf(scene, entity, "Light", undo, new FakeBrowser());

        Assert.True(component.HasEnabledToggle);
        Assert.DoesNotContain("Enabled", component.Rows.Select(row => row.Label));
        component.IsEnabled = false;
        Assert.False(scene.GetField<bool>(entity, "Light", "enabled"));
        undo.Undo();
        Assert.True(scene.GetField<bool>(entity, "Light", "enabled"));
    }

    [Fact]   // 7
    public void Transform_has_no_enabled_toggle_and_cannot_be_removed()
    {
        var component = InspectorFixture.ComponentOf("Transform", new FakeBrowser());
        Assert.False(component.HasEnabledToggle);
        Assert.False(component.RemoveCommand.CanExecute(null));
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。
- `SchemaFixtures` は、FR-EDT-02 の `schema.json` と同じ形の小さな JSON をテストの中に書いたもの。FR-INS-03 のテストと共有する。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `ComponentHeaderTests`（行の並び、Reset、Remove、ヘルプ、表示名、有効チェック、Transform） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` のテスト名 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

- ヘルプで実際にブラウザが開くことは、偽物でなく `ShellBrowser` で 1 回試し、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- Remove の Undo で、コンポーネントの並び順が元の位置に戻るか。エディタのデータ（FR-ECS-06）がコンポーネントの順を持つなら、その位置に戻す。
- 折りたたみの状態（`IsExpanded`）は、選択を替えて戻したときに保つか。仕様書に無いので、まず保たない（作り直す）形で作り、困ったら報告する。
- 表に載せる型の URL（`class-Light.html`、`class-Camera.html`、`class-MeshRenderer.html`、`class-Transform.html`）が、今の Unity のマニュアルで開けることを 1 回確かめる。開けない型は表に載せない（(?) が無効になる）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. ヘルプの URL は `https://docs.unity3d.com/Manual/class-<型名>.html` の形をエディタの中の表で引く。表に無い型（マニュアルのページが無い型）の (?) は無効にする（25_Inspector 3.6 節の (5)、S-02 の注。D-PH-15 の (5)。2026-11-23 に、検索ページを開く案から仕様書に合わせて直した）。型情報には足さない（D-EDT-17 の (5) と同じ）。
2. 有効チェックは、C++ のコンポーネントの `enabled` という名前の bool のフィールドで表し、行ではなくヘッダのチェックとして出す。Transform には付けない（D-EDT-17 の (5) と同じ）。
3. コンポーネントとフィールドの表示名は、Unity の NicifyVariableName と同じ規則で作る。FR-INS-05 の UI 自動化の期待値も、この規則で作る（D-EDT-17 の (5) と同じ）。
4. Transform は外せない（⋮ の Remove を無効にする。Unity と同じ）。
5. 行の形（2026-11-23。実装済みのコードに合わせた）: 実装済みの `FieldViewModel` は `sealed`、`Fields` は `IReadOnlyList<FieldViewModel>` で、検証済み（FR-EDT-02）。作り直さず、画面に出す行は新しい `Rows`（`InspectorRowViewModel` の並び）に持ち、行は `FieldViewModel` を包む `FieldRowViewModel` にする。`Fields` は型情報の全フィールドの入れ物として残す（`enabled` のヘッダのチェックと Reset が使う）。
6. Light の Shadow Type: フィールド名は `shadowType` にし、Nicify で「Shadow Type」にする（S-03、D-PH-18。FR-INS-05 の決めたこと 5）。テストの見本 `SchemaFixtures.LightLike` も `shadowType` にする。
