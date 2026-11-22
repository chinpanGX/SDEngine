# FR-INS-05 基本コンポーネントの Inspector 表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、S-03 の図と注）、[02_規約](../../仕様書/基盤/02_規約.md) の回転と角度の決まり、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、決定記録（D-EDT-16、D-EDT-17、D-TST-09）、規約から作った。FR-INS-01〜04 の Inspector と、親子関係と Transform システム（FR-ECS-02。Transform）、エディタ側のデータ保持（FR-ECS-06。Transform の手書きの窓口、D-ECS-08）の上に作る。

### 受け入れ条件（仕様書のまま）

1. Transform / Light / Camera を編集して Undo できる。
2. UI 自動化（FlaUI）: Transform、Light、Camera、Mesh Renderer の項目が、S-03 の並びと名前で存在する（画素は判定しない。期待値は 02 の S-03 から作る）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Light.h`、`Scene/Camera.h`、`Scene/MeshRenderer.h` | `SDEngine::Scene::Light`、`Camera`、`MeshRenderer` | データだけの構造体（D-ECS-05）。FR-ECS-02 の `Scene/Transform.h` と同じく `SDENGINE_COMPONENT`（FR-ECS-05）で登録し、`category` は Rendering（S-03 のポップアップ）。名前は Unity と同じ（D-CNV-06）。光の単位は物理単位（D-CNV-04）。フィールドは下の表 |
| Editor.Core | `Inspector/TransformEditorViewModel.cs` | `SDEngine.Editor.Core.Inspector.TransformEditorViewModel` | Transform の手書きの窓口 `TransformView`（FR-ECS-06）を使う Inspector。`CustomEditorAttribute("Transform")`（FR-EDT-11）を付ける。Position、Rotation、Scale を軸ラベル付きの 3 つの数値欄で出す（S-03 の注）。Rotation はクォータニオンをオイラー角（度、Z → X → Y の順に回す）で出し、入力をクォータニオンに戻す（02_規約）。数値の確定ごとに `SetFieldsCommand`（FR-EDT-08）で Undo 1 回（Q-EDT-12） |
| Editor.Core | `Math/EulerAngles.cs` | `EulerAngles.FromQuaternion`、`EulerAngles.ToQuaternion` | Unity と同じ順序（Z、X、Y）の変換 |
| Editor.Core | `Inspector/LayerMaskFieldViewModel.cs` | `LayerMaskFieldViewModel` | Camera の Volume Mask の欄。Nothing、Everything と、Layer ごとのチェック（仕様書 3.4 節の「LayerMask の選び方」）。Layer の名前は FR-INS-01 の `TagLayerDefaults` |
| Editor.Core | `Inspector/LightIntensityUnits.cs` | `LightIntensityUnits.For(lightType)` | Light の Type ごとの Intensity の単位の表（D-EDT-17 の (6)）。Directional = lux、Point / Spot = lm（D-CNV-04 の cd を選ぶ場面は、Light の機能を作るときに足す）。`InspectorViewModelBuilder` が Light の `intensity` の行の `Unit` をこの表で差し替え、Type が変わったら付け直す。型情報の `meta.unit` には Type ごとの値を持たせない |
| Editor | `Inspector/TransformEditor.xaml` | — | 3 行 × X / Y / Z の数値欄 |
| Editor | Inspector の部品（FR-INS-01〜03 の XAML） | AutomationId | `Inspector.<コンポーネントの型名>.<フィールド名>`。ヘッダは `Inspector.<型名>.Header`。Transform の軸は `Inspector.Transform.position.X` のように軸名を足す |
| テストシーン | `Tests/Scenes/inspector_basic.json` | — | FR-ECS-06 のシーンの JSON。Directional Light（Transform、Light）、Camera（Transform、Camera）、Cube（Transform、Mesh Renderer）の 3 つ（D-TST-09） |
| UI テスト | `Tests/Editor.UiTests/Inspector/BasicComponentsTests.cs` | — | 受け入れ条件 2。FlaUI で本物の Editor.exe を `--test-scene Tests/Scenes/inspector_basic.json`（D-EDT-16）で起動し、要素（AutomationId）の存在、ラベル、並び順を確かめる。画素は見ない |

**3 つのコンポーネントのフィールド**（表示名は FR-INS-02 の Nicify の規則で作る。`enabled` はヘッダの有効チェックになり、行には出ない。D-EDT-17 の (5)）:

| コンポーネント | フィールド（並び順）と既定値 | 表示（行のラベル） |
|---|---|---|
| Light | `enabled`（true）、`type`（enum: Directional / Point / Spot。既定 Directional）、`color`（Color。白）、`intensity`（float、min 0。既定 1）、`shadows`（enum: NoShadows / SoftShadows。既定 NoShadows。25_Inspector と 12_描画 の Shadow Type。D-PH-15） | Type、Color、Intensity、Shadows（S-03 の 4 項目） |
| Camera | `enabled`（true）、`projection`（enum: Perspective / Orthographic。既定 Perspective）、`fieldOfView`（float、range 1〜179。既定 60）、`nearClipPlane`（既定 0.3。`meta.header` が「Clipping Planes」）、`farClipPlane`（既定 1000）、`volumeMask`（LayerMask。既定は全 Layer。S-03 の注） | Projection、Field Of View、（見出し）Clipping Planes、Near Clip Plane、Far Clip Plane、Volume Mask |
| Mesh Renderer | `enabled`（true）、`materials`（Material のアセット参照の並び） | Materials（行はアセット参照の欄ができてから出る。下の注） |

- Light、Camera、Mesh Renderer の Inspector は、FR-INS-03 の型情報からの自動表示で出す（手書きの Inspector を作らない）。手書きは Transform だけ（D-ECS-08 の窓口は Transform と EntityInfo）。
- Light の Range、Spot Angle（Type で出し分ける項目。`visibleIf`、FR-INS-03）は、この要件では足さない。Light の機能を作るまとまりで足す。
- **Mesh Renderer の Materials の行は、表で後ろの要件に依存する。** アセット参照の欄は、GUID と .meta（FR-PRJ-05）とアセット参照フィールドの割り当て（FR-INS-07）で作る（FR-INS-03 の注）。この要件の UI テストは、Mesh Renderer のヘッダの存在までを確かめ、Materials の行の確かめは FR-INS-07 のときに同じテストに足す。
- `Tests/Editor.UiTests/` と FlaUI は、表で先にある「Unity 風ダークテーマ」（FR-EDT-06）で作る。`RunTests.bat` に入れ、対話のデスクトップが無いときは理由付きの SKIP にする（[40_検証](../../仕様書/品質/40_検証.md) §3.2）。

### 手順

1. Light、Camera、Mesh Renderer の構造体と型情報の登録を、上の表のフィールドで作る。既定値の一致のテスト（FR-EDT-02 の `SchemaWriterTests`）が、この 3 つでも通ることを確かめる。
2. `EulerAngles` のテストを先に書き（下の 1）、実装する。
3. `TransformEditorViewModel` と、Light、Camera を編集して Undo するテストを先に書き（下の 2、3）、実装する。
4. `LightIntensityUnits` のテストを先に書き（下の 4）、`InspectorViewModelBuilder` につなぐ。
5. `TransformEditor.xaml` と `LayerMaskFieldViewModel` を作り、部品に AutomationId を付ける。
6. `Tests/Scenes/inspector_basic.json` を作り、UI テストを書く（下の 5）。
7. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Inspector/BasicComponentsEditTests.cs
public class BasicComponentsEditTests
{
    [Theory]  // 1
    [InlineData(50f, -30f, 0f)]
    [InlineData(0f, 90f, 0f)]
    [InlineData(10f, 20f, 30f)]
    public void Euler_angles_round_trip_through_the_quaternion_in_ZXY_order(float x, float y, float z)
    {
        var q = EulerAngles.ToQuaternion(new Vector3(x, y, z));
        var back = EulerAngles.FromQuaternion(q);
        Assert.Equal(x, back.X, 1e-4f);
        Assert.Equal(y, back.Y, 1e-4f);
        Assert.Equal(z, back.Z, 1e-4f);
    }

    [Fact]   // 2
    public void Editing_transform_position_is_one_undo_step()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Directional Light");
        inspector.Transform!.Position.Y.Commit(3.0f);
        Assert.Equal(3.0f, scene.GetTransform(entity).Position.Y);
        undo.Undo();
        Assert.Equal(0.0f, scene.GetTransform(entity).Position.Y);
    }

    [Theory]  // 3
    [InlineData("Light", "intensity")]
    [InlineData("Camera", "fieldOfView")]
    public void Editing_a_light_or_camera_field_can_be_undone(string component, string field) { }

    [Fact]   // 4
    public void Light_intensity_unit_follows_the_light_type()
    {
        var light = InspectorFixture.ComponentOfNew("Light");
        var intensity = light.Field<FloatFieldViewModel>("intensity");
        Assert.Equal("lux", intensity.Unit);                    // Directional
        light.Field<EnumFieldViewModel>("type").Commit("Point");
        Assert.Equal("lm", intensity.Unit);
    }
}

// Tests/Editor.UiTests/Inspector/BasicComponentsTests.cs（5。受け入れ条件 2）
// Editor.exe を --test-scene Tests/Scenes/inspector_basic.json で起動する
public class BasicComponentsTests : IClassFixture<EditorAppFixture>
{
    [Fact]
    public void Inspector_shows_transform_and_light_items_in_the_S03_order()
    {
        var inspector = this.app.SelectEntityAndGetInspector("Directional Light");
        Assert.Equal(["Transform", "Light"], inspector.ComponentHeaders());
        Assert.Equal(["Position", "Rotation", "Scale"], inspector.RowLabels("Transform"));
        Assert.Equal(["Type", "Color", "Intensity", "Shadows"], inspector.RowLabels("Light"));
        Assert.Equal(["X", "Y", "Z"], inspector.AxisLabels("Transform", "Position"));
    }

    [Fact]
    public void Inspector_shows_camera_items_in_order()
    {
        var inspector = this.app.SelectEntityAndGetInspector("Camera");
        Assert.Equal(["Transform", "Camera"], inspector.ComponentHeaders());
        Assert.Equal(["Projection", "Field Of View", "Clipping Planes", "Near Clip Plane", "Far Clip Plane", "Volume Mask"],
                     inspector.RowLabels("Camera"));     // 見出しの行も並びに含める
    }

    [Fact]
    public void Inspector_shows_the_mesh_renderer_header()
    {
        var inspector = this.app.SelectEntityAndGetInspector("Cube");
        Assert.Equal(["Transform", "Mesh Renderer"], inspector.ComponentHeaders());
        // Materials の行は、アセット参照の欄ができる FR-INS-07 で足す
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Transform / Light / Camera の編集と Undo | `BasicComponentsEditTests`（xUnit） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. S-03 の並びと名前（UI 自動化） | `BasicComponentsTests`（FlaUI。L2）。Mesh Renderer はヘッダまで。Materials の行は FR-INS-07 で足す | `Build/test-results.txt` の UI 自動化の行。デスクトップが無くて SKIP のときは、その理由の行 |
| 既定値（FR-INS-03 の条件を 3 つの型にも） | FR-EDT-02 の `SchemaWriterTests` | `Build/test-log.txt` |
| Light の単位の切り替え（D-EDT-17 の (6)） | `Light_intensity_unit_follows_the_light_type` | `Build/test-log.txt` |

### 実装で確かめること

- クォータニオンから戻したオイラー角が、入力と違う組（例: X が 180 を超える）に化けないか。化けるなら、Unity と同じく最後に入力したオイラー角をエディタ側で覚えて表示に使うかを報告する（保存はクォータニオン）。
- FlaUI で、WPF の Expander の中の行のラベルを、並び順どおりに取れるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 項目の範囲: Light は S-03 の 4 項目（Type、Color、Intensity、Shadows。Shadows の値は No Shadows / Soft Shadows。影の要件 FR-RND-04 の決めたことと仕様書に合わせた）。Camera は Unity の名前で Projection、Field of View、Clipping Planes（Near、Far）と Volume Mask。Mesh Renderer は Materials（アセット参照なので、表示は FR-PRJ-05 のあと）。ほかの項目は、それぞれの機能を作るときに足す。表示名は FR-INS-02 の Nicify の規則で作る（「Field Of View」「Near Clip Plane」）。
2. Light の Intensity の単位は、Type ごとの単位の表（Directional = lux、Point / Spot = lm）をエディタに持って差し替える（D-EDT-17 の (6) と同じ）。
3. UI テストのエンティティは、Editor.exe の `--test-scene <JSON>` で FR-ECS-06 の JSON を読ませて作る（D-EDT-16 と同じ）。JSON は `Tests/Scenes/` に置く（D-TST-09）。
4. AutomationId は `Inspector.<コンポーネントの型名>.<フィールド名>`、ヘッダは `Inspector.<型名>.Header`。
