using Xunit;

namespace SDEngine.Editor.UiTests;

// 受け入れ条件 2（FR-INS-05）: Transform、Light、Camera、Mesh Renderer の項目が、S-03 の並びと名前で存在する（画素は判定しない）。
// 本物の Editor.exe を --test-scene Tests/Scenes/inspector_basic.scene --select <エンティティ名> で起動する（D-EDT-16、D-EDT-19）。
// Mesh Renderer の Materials の行と Mesh Filter の Mesh の行は、「アセット参照フィールドの割り当て」（FR-INS-07）が同じテストに足す（D-PH-20）。
public class BasicComponentsTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";

    [DesktopFact]
    public void Inspector_shows_transform_and_light_items_in_the_S03_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Directional Light");
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Light"], inspector.ComponentHeaders());
        Assert.Equal(["Position", "Rotation", "Scale"], inspector.RowLabels("Transform"));
        Assert.Equal(["Type", "Color", "Intensity", "Shadow Type"], inspector.RowLabels("Light"));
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

    [DesktopFact]
    public void Inspector_shows_camera_items_in_order()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Camera");
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Camera"], inspector.ComponentHeaders());
        // 見出し（Clipping Planes）の行も並びに含める
        Assert.Equal(["Projection", "Field Of View", "Clipping Planes", "Near Clip Plane", "Far Clip Plane", "Volume Mask"],
                     inspector.RowLabels("Camera"));
        Assert.True(inspector.Exists("Inspector.Camera.projection"));
        Assert.True(inspector.Exists("Inspector.Camera.fieldOfView"));
        Assert.True(inspector.Exists("Inspector.Camera.nearClipPlane"));
        Assert.True(inspector.Exists("Inspector.Camera.farClipPlane"));
        Assert.True(inspector.Exists("Inspector.Camera.volumeMask"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void Inspector_shows_the_mesh_filter_and_mesh_renderer_headers()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Cube");
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Mesh Filter", "Mesh Renderer"], inspector.ComponentHeaders());
        // Mesh Filter の Mesh の行と Mesh Renderer の Materials の行は、FR-INS-07 で足す（D-PH-20）
        Assert.True(inspector.Exists("Inspector.MeshRenderer.Header"));
        Assert.True(inspector.Exists("Inspector.MeshFilter.Header"));
        app.CloseNormally();
    }
}
