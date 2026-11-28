using Xunit;

namespace SDEngine.Editor.UiTests;

// 受け入れ条件 2（FR-INS-05）: Transform、Light、Camera、Mesh Renderer の項目が、S-03 の並びと名前で存在する（画素は判定しない）。
// 本物の Editor.exe を --test-scene Tests/Scenes/inspector_basic.scene --select <エンティティ名> で起動する（D-EDT-16、D-EDT-19）。
// Mesh Renderer の Materials の行と Mesh Filter の Mesh の行は、「アセット参照フィールドの割り当て」（FR-INS-07）が足した（D-PH-20）。
public class BasicComponentsTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";
    // Point Light と Spot Light を持つシーン（Light の Type ごとの行の出し分け。FR-RND-03）
    private const string LightsScene = "Tests/Scenes/inspector_lights.scene";

    [DesktopFact]
    public void Inspector_shows_transform_and_light_items_in_the_S03_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Directional Light");
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Light"], inspector.ComponentHeaders());
        Assert.Equal(["Position", "Rotation", "Scale"], inspector.RowLabels("Transform"));
        Assert.Equal(["Type", "Color", "Intensity", "Shadow Type", "Depth Bias", "Normal Bias"], inspector.RowLabels("Light"));   // Shadow Type が Soft Shadows のときは Depth Bias と Normal Bias が足される（FR-RND-04）
        Assert.Equal(["X", "Y", "Z"], inspector.AxisLabels("Transform", "Position"));
        Assert.Equal(["X", "Y", "Z"], inspector.AxisLabels("Transform", "Rotation"));
        Assert.Equal(["X", "Y", "Z"], inspector.AxisLabels("Transform", "Scale"));
        // 値を入れる部品（AutomationId は Inspector.<型名>.<フィールド名>）
        Assert.True(inspector.Exists("Inspector.Transform.localPosition.X"));
        Assert.True(inspector.Exists("Inspector.Transform.localRotation.Z"));
        Assert.True(inspector.Exists("Inspector.Light.type"));
        Assert.True(inspector.Exists("Inspector.Light.color.R"));
        Assert.True(inspector.Exists("Inspector.Light.intensity"));
        Assert.True(inspector.Exists("Inspector.Light.shadowType"));
        app.CloseNormally();
    }

    // Light の Range、Spot Angle、Inner Spot Angle は、Type が Point / Spot のときだけ出る（FR-RND-03。`visibleIf`）。
    [DesktopFact]
    public void Inspector_shows_the_range_row_for_a_point_light()
    {
        using var app = EditorApp.Launch(testScene: LightsScene, select: "Point Light");
        var inspector = app.Inspector();

        Assert.Equal(["Type", "Range", "Color", "Intensity", "Shadow Type"], inspector.RowLabels("Light"));
        Assert.True(inspector.Exists("Inspector.Light.range"));
        Assert.False(inspector.Exists("Inspector.Light.spotAngle"));
        Assert.False(inspector.Exists("Inspector.Light.innerSpotAngle"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void Inspector_shows_the_range_and_spot_angle_rows_for_a_spot_light()
    {
        using var app = EditorApp.Launch(testScene: LightsScene, select: "Spot Light");
        var inspector = app.Inspector();

        Assert.Equal(["Type", "Range", "Spot Angle", "Inner Spot Angle", "Color", "Intensity", "Shadow Type"], inspector.RowLabels("Light"));
        Assert.True(inspector.Exists("Inspector.Light.range"));
        Assert.True(inspector.Exists("Inspector.Light.spotAngle"));
        Assert.True(inspector.Exists("Inspector.Light.innerSpotAngle"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void Inspector_shows_camera_items_in_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Camera");
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Camera"], inspector.ComponentHeaders());
        // 見出し（Clipping Planes）の行も並びに含める
        // Background Type と Background Color は Projection の前（D-EDT-39）
        Assert.Equal(["Background Type", "Background Color", "Projection", "Field Of View", "Clipping Planes", "Near Clip Plane",
                      "Far Clip Plane", "Volume Mask", "Aperture", "Shutter Speed", "Iso"],
                     inspector.RowLabels("Camera"));
        Assert.True(inspector.Exists("Inspector.Camera.backgroundType"));
        Assert.True(inspector.Exists("Inspector.Camera.backgroundColor.R"));
        Assert.True(inspector.Exists("Inspector.Camera.projection"));
        Assert.True(inspector.Exists("Inspector.Camera.fieldOfView"));
        Assert.True(inspector.Exists("Inspector.Camera.nearClipPlane"));
        Assert.True(inspector.Exists("Inspector.Camera.farClipPlane"));
        Assert.True(inspector.Exists("Inspector.Camera.volumeMask"));
        Assert.True(inspector.Exists("Inspector.Camera.aperture"));
        Assert.True(inspector.Exists("Inspector.Camera.shutterSpeed"));
        Assert.True(inspector.Exists("Inspector.Camera.iso"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void Inspector_shows_the_mesh_filter_and_mesh_renderer_headers()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Cube");
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Mesh Filter", "Mesh Renderer"], inspector.ComponentHeaders());
        Assert.True(inspector.Exists("Inspector.MeshRenderer.Header"));
        Assert.True(inspector.Exists("Inspector.MeshFilter.Header"));
        app.CloseNormally();
    }

    // 受け入れ条件 3（FR-INS-07。D-PH-20、D-EDT-27）: Mesh Renderer の Materials の行（S-03 の並びと名前）。ラベル「Materials」、要素の数、
    // 要素ごとの欄「Element 0」（inspector_basic.scene の Cube は、内蔵の既定の Material を 1 つ持つ）、「+」と「−」。画素は判定しない。
    // 操作は UI 自動化の呼び出し（Invoke、Value）だけで、本物のマウスとキーは使わない。
    [DesktopFact]
    public void Inspector_shows_the_mesh_renderer_materials_row_in_the_S03_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Cube");
        var inspector = app.Inspector();

        Assert.Equal(["Mesh"], inspector.RowLabels("MeshFilter"));
        Assert.Equal(["Materials"], inspector.RowLabels("MeshRenderer"));
        Assert.True(inspector.Exists("Inspector.MeshFilter.mesh"));
        Assert.True(inspector.Exists("Inspector.MeshRenderer.materials.Label"));
        Assert.Equal("1", inspector.TextBox("Inspector.MeshRenderer.materials.Size").Text);
        Assert.True(inspector.Exists("Inspector.MeshRenderer.materials.Element0"));
        Assert.Equal("Element 0", inspector.Text("Inspector.MeshRenderer.materials.Element0.Label"));
        Assert.False(inspector.Exists("Inspector.MeshRenderer.materials.Element1"));
        Assert.True(inspector.Exists("Inspector.MeshRenderer.materials.Add"));
        Assert.True(inspector.Exists("Inspector.MeshRenderer.materials.Remove"));

        // 「+」で要素が増える（Undo の対象のデータの変更は、xUnit の ViewModel テストが確かめる）
        inspector.Invoke("Inspector.MeshRenderer.materials.Add");
        Assert.Equal("2", inspector.TextBox("Inspector.MeshRenderer.materials.Size").Text);
        Assert.True(inspector.Exists("Inspector.MeshRenderer.materials.Element1"));
        app.CloseNormally();
    }
}
