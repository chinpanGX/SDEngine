# FR-INS-05 基本コンポーネントの Inspector 表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [25_Inspector](../../仕様書/エディタ/25_Inspector.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[25_Inspector](../../仕様書/エディタ/25_Inspector.md) §2、S-03 の図と注）、[02_規約](../../仕様書/基盤/02_規約.md) の回転と角度の決まり、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、決定記録（D-EDT-16、D-EDT-17、D-EDT-19、D-TST-09、D-ENG-59、D-PH-20）、規約から作った。FR-INS-01〜04 の Inspector と、親子関係と Transform システム（FR-ECS-02。Transform）、エディタ側のデータ保持（FR-ECS-06。Transform の手書きの窓口、D-ECS-08）の上に作る。

### 受け入れ条件（仕様書のまま）

1. Transform / Light / Camera を編集して Undo できる。
2. UI 自動化（FlaUI）: Transform、Light、Camera、Mesh Renderer の項目が、S-03 の並びと名前で存在する（画素は判定しない。期待値は 02 の S-03 から作る）。Mesh Renderer の Materials の行は、「アセット参照フィールドの割り当て」（FR-INS-07）で確かめる（D-PH-20）。

（2 の最後の文は D-PH-20 の文から書いた。仕様書が直ったら、その文に合わせる。）

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/Light.h`、`Scene/Camera.h`、`Scene/MeshFilter.h`、`Scene/MeshRenderer.h` | `SDEngine::Scene::Light`、`Camera`、`MeshFilter`、`MeshRenderer` | データだけの構造体（D-ECS-05）。FR-ECS-02 の `Scene/Transform.h` と同じく `SDENGINE_COMPONENT`（FR-ECS-05）で登録し、`category` は Rendering（S-03 のポップアップ）。名前は Unity と同じ（D-CNV-06）。光の単位は物理単位（D-CNV-04）。フィールドは下の表 |
| Editor.Core | `Inspector/TransformEditorViewModel.cs` | `SDEngine.Editor.Core.Inspector.TransformEditorViewModel` | Transform の手書きの窓口 `TransformView`（FR-ECS-06）を使う Inspector。`CustomEditorAttribute("Transform")`（FR-EDT-11）を付ける。Position、Rotation、Scale を軸ラベル付きの 3 つの数値欄で出す（S-03 の注）。Rotation はクォータニオンをオイラー角（度、Z → X → Y の順に回す）で出し、入力をクォータニオンに戻す（02_規約）。数値の確定ごとに `SetFieldsCommand`（FR-EDT-08）で Undo 1 回（Q-EDT-12） |
| Editor.Core | `Math/EulerAngles.cs` | `EulerAngles.FromQuaternion`、`EulerAngles.ToQuaternion` | Unity と同じ順序（Z、X、Y）の変換 |
| Editor.Core | `Inspector/LayerMaskFieldViewModel.cs` | `LayerMaskFieldViewModel` | Camera の Volume Mask の欄。Nothing、Everything と、Layer ごとのチェック（仕様書 3.4 節の「LayerMask の選び方」）。Layer の名前は FR-INS-01 の `TagLayerDefaults` |
| Editor.Core | `Inspector/LightIntensityUnits.cs` | `LightIntensityUnits.For(lightType)` | Light の Type ごとの Intensity の単位の表（D-EDT-17 の (6)）。Directional = lux、Point / Spot = lm（D-CNV-04 の cd を選ぶ場面は、Light の機能を作るときに足す）。`InspectorViewModelBuilder` が Light の `intensity` の行の `Unit` をこの表で差し替え、Type が変わったら付け直す。型情報の `meta.unit` には Type ごとの値を持たせない |
| Editor | `Inspector/TransformEditor.xaml` | — | 3 行 × X / Y / Z の数値欄 |
| Editor | Inspector の部品（FR-INS-01〜03 の XAML） | AutomationId | `Inspector.<コンポーネントの型名>.<フィールド名>`。ヘッダは `Inspector.<型名>.Header`。Transform の軸は `Inspector.Transform.localPosition.X` のように軸名を足す。フィールド名は型情報の名前（Unity のシリアライズ名から `m_` を除いたもの。D-ENG-61 (7)） |
| テストシーン | `Tests/Scenes/inspector_basic.scene` | — | FR-ECS-06 のシーンのファイル（YAML）。Directional Light（Transform、Light）、Camera（Transform、Camera）、Cube（Transform、Mesh Filter、Mesh Renderer）の 3 つ（D-TST-09）。Cube の Mesh Filter の `mesh` と Mesh Renderer の `materials` は、この要件では空（無参照）にする |
| Editor | `App.xaml.cs`（変える） | `--test-scene <シーンのファイル>`、`--select <エンティティ名>` | UI テスト用の起動の引数。`--test-scene` は FR-ECS-06 のシーンのファイルを読む（D-EDT-16）。`--select` は、読んだシーンのその名前のエンティティを選んだ状態（`SelectionService.Set`）で起動する。複数は `,` で区切る（D-EDT-19）。選ぶ UI（Hierarchy の FR-HIE-01、クリック選択の FR-SV-04）は表で後ろにあるので、この要件で最初に使う UI テストのために作る |
| Core | `Core/Reflection/FieldJson.h`、`Core/Reflection/TypeInfo.h`、`Core/Reflection/SchemaWriter.cpp`（編集結果とランタイム応答のやり取り（FR-EDT-03）で作ったもの。この要件では変えない） | `FieldTraits<std::vector<T>>`、`FieldInfo::element`、`FieldInfoToSchemaJson()` | 並びのフィールド（`ftype` が `list`）の C++ の型と型情報（`element`）は、表で前にある FR-EDT-03 が作る（D-ENG-70）。この要件は、最初の使い手として Mesh Renderer の `materials`（`std::vector<AssetRef>`）を登録して使い、型情報に `"element": {"ftype": "ref", "ref": ...}` が書かれることを下の 6 のテストで確かめるだけにする（D-EDT-27） |
| Asset | `Asset/ComponentYaml.cpp`（FR-ECS-05 で作ったものに足す） | — | 並びを YAML のブロックの並び（`m_Materials:` の下に `- {fileID: , guid: , type: }`。Unity の MeshRenderer と同じ）で書き、読む。空は `[]`。Mesh Filter の `mesh` は 1 つの `AssetRef` なので、今ある `AssetRef` の読み書き（`m_Mesh: {fileID: 0}` が無参照）をそのまま使う |
| Editor.Core | `Schema/SchemaDocument.cs`（FR-EDT-02 で作ったものに足す）、`Data/ComponentData.cs` と C# のシーンの YAML（FR-ECS-06） | `FieldSchema.Element` | `element` を読む（無ければ null）。`list` の値を配列として検証し、YAML の並びを読み書きする |
| UI テスト | `Tests/Editor.UiTests/Common/EditorApp.cs`（FR-EDT-04 で作ったものに足す） | `EditorApp.Launch(testScene, select)` | `--test-scene` と `--select` を付けて Editor.exe を起動する |
| UI テスト | `Tests/Editor.UiTests/Inspector/BasicComponentsTests.cs` | — | 受け入れ条件 2。FlaUI で本物の Editor.exe を `--test-scene Tests/Scenes/inspector_basic.scene --select <エンティティ名>`（D-EDT-16、D-EDT-19）で起動し、要素（AutomationId）の存在、ラベル、並び順を確かめる。画素は見ない |

**4 つのコンポーネントのフィールド**（表示名は FR-INS-02 の Nicify の規則で作る。`enabled` はヘッダの有効チェックになり、行には出ない。D-EDT-17 の (5)）:

| コンポーネント | フィールド（並び順）と既定値 | 表示（行のラベル） |
|---|---|---|
| Light | `enabled`（true）、`type`（enum: Directional / Point / Spot。既定 Directional）、`color`（Color。白）、`intensity`（float、min 0。既定 1）、`shadowType`（enum: NoShadows / SoftShadows。既定 NoShadows。25_Inspector と 12_描画 の Shadow Type。D-PH-15、D-PH-18） | Type、Color、Intensity、Shadow Type（S-03 の 4 項目） |
| Camera | `enabled`（true）、`projection`（enum: Perspective / Orthographic。既定 Perspective）、`fieldOfView`（float、range 1〜179。既定 60）、`nearClipPlane`（既定 0.3。`meta.header` が「Clipping Planes」）、`farClipPlane`（既定 1000）、`volumeMask`（LayerMask。既定は全 Layer。S-03 の注） | Projection、Field Of View、（見出し）Clipping Planes、Near Clip Plane、Far Clip Plane、Volume Mask |
| Mesh Filter | `mesh`（`AssetRef`。`ftype` は `ref`、`assetType` は Mesh。既定は無参照）。クラス ID は Unity と同じ 33、`category` は Rendering、ファイルの名前は `m_Mesh`（D-ENG-59 (C)、D-ENG-61 (7)。仮 ID D-ECS-10。20_ECS 3.3 節） | Mesh（行は FR-INS-07 でアセット参照の欄ができてから出る。下の注） |
| Mesh Renderer | `enabled`（true）、`materials`（`std::vector<AssetRef>`。`ftype` は `list`、`element` は `ref`（`assetType` は Material）。既定は空） | Materials（行は FR-INS-07 で並びの行ができてから出る。下の注） |

- Light、Camera、Mesh Filter、Mesh Renderer の Inspector は、FR-INS-03 の型情報からの自動表示で出す（手書きの Inspector を作らない）。手書きは Transform だけ（D-ECS-08 の窓口は Transform と EntityInfo）。
- Light の Range、Spot Angle（Type で出し分ける項目。`visibleIf`、FR-INS-03）は、この要件では足さない。Light の機能を作るまとまりで足す。
- **Mesh Renderer の Materials の行は、この要件の受け入れ条件ではない。** アセット参照の欄は GUID と .meta（FR-PRJ-05）が無いと作れないので、Materials の行の受け入れ条件はアセット参照フィールドの割り当て（FR-INS-07）に移した（D-PH-20）。この要件の UI テストは、Mesh Renderer のヘッダの存在までを確かめ、FR-INS-07 が同じテストに Materials の行を足す。`materials` のフィールド（C++ の並びの型と型情報と YAML）は、この要件で作り、既定値の一致（`SchemaWriterTests`）と YAML の往復で確かめる（行が無くてもデータは持つ。描画データ受け渡し（FR-ECS-04）が読むため）。
- メッシュの参照は、Unity と同じく Mesh Filter の `mesh` に持つ（ECS から RenderGraph への描画データ受け渡し（FR-ECS-04）の決めたこと。仮 ID D-ECS-10）。Mesh Renderer は `enabled` と `materials` のまま。`MeshFilter` の構造体と型情報の登録は、Mesh Renderer と一緒にこの要件で作り、FR-ECS-04 が読む。Mesh の行はアセット参照の欄なので、行の部品はアセット参照フィールドの割り当て（FR-INS-07）で作る。この要件の UI テストは、Mesh Filter のヘッダの存在までを確かめる。
- `Tests/Editor.UiTests/` と FlaUI は、表で先にある「Unity 風ダークテーマ」（FR-EDT-06）で作る。`RunTests.bat` に入れ、対話のデスクトップが無いときは理由付きの SKIP にする（[40_検証](../../仕様書/品質/40_検証.md) §3.2）。

### 手順

1. 並びのフィールドのうち、この要件で足す分（C++ と C# の YAML の並び、`FieldSchema.Element`）を、テストを先に書いて足す（下の 6）。C++ の型と型情報の `element`（`FieldTraits<std::vector<T>>`、`FieldInfo::element`）は FR-EDT-03 で作ってあるものを使う。
2. Light、Camera、Mesh Filter、Mesh Renderer の構造体と型情報の登録を、上の表のフィールドで作る。既定値の一致のテスト（FR-EDT-02 の `SchemaWriterTests`）が、この 4 つでも通ることを確かめる。
3. `EulerAngles` のテストを先に書き（下の 1）、実装する。
4. `TransformEditorViewModel` と、Light、Camera を編集して Undo するテストを先に書き（下の 2、3）、実装する。
5. `LightIntensityUnits` のテストを先に書き（下の 4）、`InspectorViewModelBuilder` につなぐ。
6. `TransformEditor.xaml` と `LayerMaskFieldViewModel` を作り、部品に AutomationId を付ける。
7. `App.xaml.cs` に `--test-scene` と `--select` を足す（D-EDT-16、D-EDT-19）。`Tests/Scenes/inspector_basic.scene` を作り、UI テストを書く（下の 5）。
8. `Tests\RunTests.bat` を回す。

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
// Editor.exe を --test-scene Tests/Scenes/inspector_basic.scene --select <エンティティ名> で起動する（D-EDT-19）
public class BasicComponentsTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";

    [Fact]
    public void Inspector_shows_transform_and_light_items_in_the_S03_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Directional Light");
        var inspector = app.Inspector();
        Assert.Equal(["Transform", "Light"], inspector.ComponentHeaders());
        Assert.Equal(["Position", "Rotation", "Scale"], inspector.RowLabels("Transform"));
        Assert.Equal(["Type", "Color", "Intensity", "Shadow Type"], inspector.RowLabels("Light"));
        Assert.Equal(["X", "Y", "Z"], inspector.AxisLabels("Transform", "Position"));
    }

    [Fact]
    public void Inspector_shows_camera_items_in_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Camera");
        var inspector = app.Inspector();
        Assert.Equal(["Transform", "Camera"], inspector.ComponentHeaders());
        Assert.Equal(["Projection", "Field Of View", "Clipping Planes", "Near Clip Plane", "Far Clip Plane", "Volume Mask"],
                     inspector.RowLabels("Camera"));     // 見出しの行も並びに含める
    }

    [Fact]
    public void Inspector_shows_the_mesh_filter_and_mesh_renderer_headers()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Cube");
        var inspector = app.Inspector();
        Assert.Equal(["Transform", "Mesh Filter", "Mesh Renderer"], inspector.ComponentHeaders());
        // Mesh Filter の Mesh の行と Mesh Renderer の Materials の行は、FR-INS-07 で足す（D-PH-20）
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Transform / Light / Camera の編集と Undo | `BasicComponentsEditTests`（xUnit） | `Build/test-results.txt` の「L1 C# unit tests」の行と、`Build/test-log.txt` |
| 2. S-03 の並びと名前（UI 自動化） | `BasicComponentsTests`（FlaUI。L2。`--select` で選んで起動）。Mesh Filter と Mesh Renderer はヘッダまで。Materials の行は FR-INS-07 の受け入れ条件（D-PH-20） | `Build/test-results.txt` の UI 自動化の行。デスクトップが無くて SKIP のときは、その理由の行 |
| 既定値（FR-INS-03 の条件を 4 つの型にも） | FR-EDT-02 の `SchemaWriterTests` | `Build/test-log.txt` |
| Light の単位の切り替え（D-EDT-17 の (6)） | `Light_intensity_unit_follows_the_light_type` | `Build/test-log.txt` |
| （補助）並びのフィールド（`materials`） | 下の 6（doctest と xUnit）: 型情報の `ftype` が `list` で `element` が Material の `ref`、既定値が空。2 つの要素を持つ `materials` が C++ と C# の YAML で往復して一致する | `Build/test-log.txt` |

### 実装で確かめること

- クォータニオンから戻したオイラー角が、入力と違う組（例: X が 180 を超える）に化けないか。化けるなら、Unity と同じく最後に入力したオイラー角をエディタ側で覚えて表示に使うかを報告する（保存はクォータニオン）。
- FlaUI で、WPF の Expander の中の行のラベルを、並び順どおりに取れるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 項目の範囲: Light は S-03 の 4 項目（Type、Color、Intensity、Shadow Type。Shadow Type の値は No Shadows / Soft Shadows。影の要件 FR-RND-04 の決めたことと仕様書に合わせた）。Camera は Unity の名前で Projection、Field of View、Clipping Planes（Near、Far）と Volume Mask。Mesh Renderer は Materials（アセット参照なので、表示は FR-PRJ-05 のあと）。ほかの項目は、それぞれの機能を作るときに足す。表示名は FR-INS-02 の Nicify の規則で作る（「Field Of View」「Near Clip Plane」）。
2. Light の Intensity の単位は、Type ごとの単位の表（Directional = lux、Point / Spot = lm）をエディタに持って差し替える（D-EDT-17 の (6) と同じ）。
3. UI テストのエンティティは、Editor.exe の `--test-scene <シーンのファイル>` で FR-ECS-06 のシーンのファイルを読ませて作る（D-EDT-16 と同じ）。ファイルは `Tests/Scenes/<名前>.scene` に置く（D-ENG-59）。選ぶのは `--select <エンティティ名>`（D-EDT-19）。
4. AutomationId は `Inspector.<コンポーネントの型名>.<フィールド名>`、ヘッダは `Inspector.<型名>.Header`。
5. Light の Shadow Type のフィールド名（2026-11-23）: `shadowType` にする。D-EDT-17 の (5) で表示名は Nicify の規則だけで作る（型情報に表示名を足さない）ので、S-03 の「Shadow Type」になる名前にする（前の `shadows` では「Shadows」になり、S-03 と D-PH-18 に合わなかった）。enum の値は `NoShadows` / `SoftShadows`（Nicify で No Shadows / Soft Shadows）。ファイルの名前は `m_ShadowType`（D-ENG-59 (C)）。
6. Mesh Renderer の `materials`（2026-11-23。D-EDT-27。仮の ID）: `std::vector<AssetRef>` を持つ並びのフィールドにする。C++ の型と型情報の `element` は FR-EDT-03 で作ったものを使い、この要件は YAML の並びと C# の `FieldSchema.Element` を足す（受け持ちは下の「決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）」の 1 で改めた）。並びの行（Unity の配列の見せ方）は FR-INS-07 で作る。
7. Mesh Filter（2026-11-23。仮 ID D-ECS-10）: メッシュの参照は Unity と同じく Mesh Filter（`MeshFilter`、クラス ID 33、`category` は Rendering、フィールド `mesh: AssetRef`（`assetType` は Mesh、既定は無参照）、ファイルの名前は `m_Mesh`）に持ち、Mesh Renderer は `enabled` と `materials` のままにする（FR-ECS-04 の決めたこと、20_ECS 3.3 節）。構造体と型情報の登録はこの要件で作り（表で FR-ECS-04 より前にあるため）、`inspector_basic.scene` の Cube と UI テストに足す。Mesh の行は FR-INS-07 で作る。

### テストコード（並びのフィールド。手順 1）

```cpp
// Tests/Runtime.Tests/Core/ListFieldTests.cpp（6）
TEST_CASE("MeshRenderer materials is a list of Material references in the schema")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("MeshRenderer");
    REQUIRE(info.has_value());
    const auto field = info->get().FindField("materials");
    REQUIRE(field.has_value());
    const nlohmann::json schema = SDEngine::FieldInfoToSchemaJson(field->get());
    CHECK(schema["ftype"] == "list");
    CHECK(schema["element"]["ftype"] == "ref");
    CHECK(schema["element"]["ref"]["assetType"] == "Material");
    CHECK(schema["default"] == nlohmann::json::array());
}
// 2 つの要素を持つ materials を ComponentYaml で書いて読み、同じ値に戻る（C# の SceneYaml でも同じ）
```

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

1. 並びのフィールドの最小の形の受け持ち（決めたことの 6 を置き換える）: C++ の `FieldTraits<std::vector<T>>`、`FieldInfo::element`、型情報（`schema.json`、`protocol.json`）の `element` は、表で前にある編集結果とランタイム応答のやり取り（FR-EDT-03。D-ENG-70）で作る。この要件は、それを使って Mesh Renderer の `materials` を登録し、残りの分（C++ の `ComponentYaml.cpp` と `SceneFile.cpp` の YAML の並び、C# の `FieldSchema.Element`、`ComponentData.cs` と `SceneYaml.cs` の並び）を足す。型情報の `element` が正しく書かれることは、この要件の `ListFieldTests` で確かめる。impl/03 の実装（FR-EDT-03 は fa77d84、この要件は eb94ce6）と同じ分け方。
