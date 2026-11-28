using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Mathematics;
using Xunit;

namespace SDEngine.Editor.Tests;

// 受け入れ条件 1（FR-INS-05）: Transform / Light / Camera を編集して Undo できる。
public class BasicComponentsEditTests
{
    [Theory]
    [InlineData(50f, -30f, 0f)]
    [InlineData(0f, 90f, 0f)]
    [InlineData(10f, 20f, 30f)]
    [InlineData(-45f, 170f, -120f)]
    public void Euler_angles_round_trip_through_the_quaternion_in_ZXY_order(float x, float y, float z)
    {
        var q = EulerAngles.ToQuaternion(new Vector3(x, y, z));
        var back = EulerAngles.FromQuaternion(q);
        Assert.Equal(x, back.X, 1e-3f);
        Assert.Equal(y, back.Y, 1e-3f);
        Assert.Equal(z, back.Z, 1e-3f);
    }

    [Fact]
    public void Euler_angles_turn_Z_first_then_X_then_Y()
    {
        // Z（90）で (1,0,0) → (0,1,0)、X（90）で → (0,0,1)、Y（90）で → (1,0,0)。XYZ の順なら (0,0,-1) になる。
        var turned = Vector3.Transform(new Vector3(1, 0, 0), EulerAngles.ToQuaternion(new Vector3(90, 90, 90)));
        Assert.Equal(1f, turned.X, 1e-4f);
        Assert.Equal(0f, turned.Y, 1e-4f);
        Assert.Equal(0f, turned.Z, 1e-4f);
    }

    [Fact]
    public void Euler_angles_of_the_identity_are_zero_and_the_quaternion_is_a_unit()
    {
        Assert.Equal(Vector3.Zero, EulerAngles.FromQuaternion(Quaternion.Identity));
        var q = EulerAngles.ToQuaternion(new Vector3(33, 44, 55));
        Assert.Equal(1f, q.Length(), 1e-5f);
    }

    [Fact]
    public void Euler_angles_at_gimbal_lock_still_rebuild_the_same_rotation()
    {
        var q = EulerAngles.ToQuaternion(new Vector3(90, 40, 0));
        var again = EulerAngles.ToQuaternion(EulerAngles.FromQuaternion(q));
        Assert.True(MathF.Abs(Quaternion.Dot(q, again)) > 0.99999f);
    }

    [Fact]
    public void Editing_transform_position_is_one_undo_step()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Directional Light");

        inspector.Transform!.Position.Y.Commit(3.0f);

        Assert.Equal(3.0f, scene.GetTransform(entity).LocalPosition.Y);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.Equal(0.0f, scene.GetTransform(entity).LocalPosition.Y);
        Assert.Equal(0.0f, inspector.Transform!.Position.Y.Value);
    }

    [Fact]
    public void Editing_transform_scale_is_one_undo_step()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Cube");

        inspector.Transform!.Scale.Z.Commit(2.5f);

        Assert.Equal(2.5f, scene.GetTransform(entity).LocalScale.Z);
        undo.Undo();
        Assert.Equal(1.0f, scene.GetTransform(entity).LocalScale.Z);
    }

    [Fact]
    public void Editing_transform_rotation_stores_a_quaternion_and_is_one_undo_step()
    {
        var (scene, entity, undo, inspector) = InspectorFixture.SelectNew("Directional Light");

        inspector.Transform!.Rotation.X.Commit(50f);
        inspector.Transform!.Rotation.Y.Commit(-30f);

        var stored = scene.GetTransform(entity).LocalRotation;
        var expected = EulerAngles.ToQuaternion(new Vector3(50, -30, 0));
        Assert.True(MathF.Abs(Quaternion.Dot(stored, expected)) > 0.999999f);
        Assert.Equal(2, undo.UndoCount);
        undo.Undo();
        undo.Undo();
        Assert.Equal(Quaternion.Identity, scene.GetTransform(entity).LocalRotation);
    }

    [Fact]
    public void Rotation_shows_the_angles_that_were_typed_even_when_the_quaternion_would_give_other_angles()
    {
        var (_, _, _, inspector) = InspectorFixture.SelectNew("Cube");

        // X が 90 を超える入力は、クォータニオンから戻すと別の組（180 回した Y と Z）になる。入力のままを見せる。
        inspector.Transform!.Rotation.X.Commit(200f);

        Assert.Equal(200f, inspector.Transform!.Rotation.X.Value, 1e-3f);
        Assert.Equal(0f, inspector.Transform!.Rotation.Y.Value, 1e-3f);
    }

    [Fact]
    public void Rotation_follows_a_quaternion_changed_elsewhere()
    {
        var (scene, entity, _, inspector) = InspectorFixture.SelectNew("Cube");
        inspector.Transform!.Rotation.X.Commit(200f);

        var q = EulerAngles.ToQuaternion(new Vector3(0, 90, 0));
        scene.SetFields(entity.Id, "Transform", [("localRotation", JsonVectorsForTests.Quaternion(q))]);

        Assert.Equal(0f, inspector.Transform!.Rotation.X.Value, 1e-3f);
        Assert.Equal(90f, inspector.Transform!.Rotation.Y.Value, 1e-3f);
    }

    [Fact]
    public void Transform_rows_are_position_rotation_and_scale_with_axis_labels()
    {
        var (_, _, _, inspector) = InspectorFixture.SelectNew("Cube");
        var transform = inspector.Components.Single(component => component.TypeName == "Transform");

        Assert.Equal(["Position", "Rotation", "Scale"], transform.Rows.Select(row => row.Label));
        Assert.Equal(["X", "Y", "Z"], inspector.Transform!.Position.Components.Select(axis => axis.Label));
        Assert.Equal("Inspector.Transform.localPosition", inspector.Transform.Position.AutomationId);
        Assert.Equal("Inspector.Transform.localPosition.X", inspector.Transform.Position.X.AutomationId);
        Assert.Equal("Inspector.Transform.localRotation.Z", inspector.Transform.Rotation.Z.AutomationId);
        Assert.Equal("Inspector.Transform.localScale.Y", inspector.Transform.Scale.Y.AutomationId);
    }

    [Fact]
    public void Committing_the_same_value_pushes_nothing()
    {
        var (_, _, undo, inspector) = InspectorFixture.SelectNew("Cube");

        inspector.Transform!.Scale.X.Commit(1.0f);
        inspector.Transform!.Rotation.Z.Commit(0.0f);

        Assert.Equal(0, undo.UndoCount);
    }

    [Theory]
    [InlineData("Light", "intensity", 5.0)]
    [InlineData("Camera", "fieldOfView", 90.0)]
    public void Editing_a_light_or_camera_field_can_be_undone(string component, string field, double value)
    {
        var (scene, entity, undo, vm) = InspectorFixture.ComponentOfNew(component);
        double Stored() => double.Parse(
            scene.Find(entity.Id)!.FindComponent(component)!.Get(field)!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
        var before = Stored();

        vm.Field<FloatFieldViewModel>(field).Commit((float)value);

        Assert.Equal(value, Stored(), 1e-4);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.Equal(before, Stored(), 1e-4);
    }

    [Fact]
    public void Editing_the_light_type_and_the_camera_projection_can_be_undone()
    {
        var (lightScene, lightEntity, lightUndo, light) = InspectorFixture.ComponentOfNew("Light");
        light.Field<EnumFieldViewModel>("type").Commit("Point");
        Assert.Equal("Point", lightScene.Find(lightEntity.Id)!.FindComponent("Light")!.Get("type")!.GetValue<string>());
        lightUndo.Undo();
        Assert.Equal("Directional", lightScene.Find(lightEntity.Id)!.FindComponent("Light")!.Get("type")!.GetValue<string>());

        var (cameraScene, cameraEntity, cameraUndo, camera) = InspectorFixture.ComponentOfNew("Camera");
        camera.Field<EnumFieldViewModel>("projection").Commit("Orthographic");
        Assert.Equal("Orthographic", cameraScene.Find(cameraEntity.Id)!.FindComponent("Camera")!.Get("projection")!.GetValue<string>());
        cameraUndo.Undo();
        Assert.Equal("Perspective", cameraScene.Find(cameraEntity.Id)!.FindComponent("Camera")!.Get("projection")!.GetValue<string>());
    }

    // D-EDT-39: Camera の Background Type（既定は Skybox）と Background Color（既定は sRGB の (64, 128, 191) をリニアにした値）。
    [Fact]
    public void Editing_the_camera_background_type_and_color_can_be_undone()
    {
        var (scene, entity, undo, camera) = InspectorFixture.ComponentOfNew("Camera");
        string StoredType() => scene.Find(entity.Id)!.FindComponent("Camera")!.Get("backgroundType")!.GetValue<string>();
        Assert.Equal("Skybox", StoredType());
        camera.Field<EnumFieldViewModel>("backgroundType").Commit("SolidColor");
        Assert.Equal("SolidColor", StoredType());
        undo.Undo();
        Assert.Equal("Skybox", StoredType());

        var color = camera.Field<ColorFieldViewModel>("backgroundColor");
        Assert.Equal([0.051269457f, 0.2158605f, 0.52099556f, 1.0f], color.Value);
        color.Commit([0.25f, 0.5f, 0.75f, 1.0f]);
        Assert.Equal([0.25f, 0.5f, 0.75f, 1.0f], color.Value);
    }

    [Fact]
    public void Camera_field_of_view_is_kept_in_one_to_179()
    {
        var (_, _, _, camera) = InspectorFixture.ComponentOfNew("Camera");
        var fieldOfView = camera.Field<FloatFieldViewModel>("fieldOfView");

        fieldOfView.Commit(500f);
        Assert.Equal(179f, fieldOfView.Value);
        fieldOfView.Commit(-3f);
        Assert.Equal(1f, fieldOfView.Value);
    }

    [Fact]
    public void Light_intensity_unit_follows_the_light_type()
    {
        var (_, _, _, light) = InspectorFixture.ComponentOfNew("Light");
        var intensity = light.Field<FloatFieldViewModel>("intensity");
        Assert.Equal("lux", intensity.Unit);                    // Directional
        Assert.True(intensity.HasUnit);

        light.Field<EnumFieldViewModel>("type").Commit("Point");
        Assert.Equal("lm", intensity.Unit);
        light.Field<EnumFieldViewModel>("type").Commit("Spot");
        Assert.Equal("lm", intensity.Unit);
        light.Field<EnumFieldViewModel>("type").Commit("Directional");
        Assert.Equal("lux", intensity.Unit);
    }

    [Fact]
    public void Light_intensity_unit_is_updated_when_undo_changes_the_type()
    {
        var (_, _, undo, light) = InspectorFixture.ComponentOfNew("Light");
        var intensity = light.Field<FloatFieldViewModel>("intensity");
        light.Field<EnumFieldViewModel>("type").Commit("Point");

        undo.Undo();

        Assert.Equal("lux", intensity.Unit);
    }

    [Theory]
    [InlineData("Directional", "lux")]
    [InlineData("Point", "lm")]
    [InlineData("Spot", "lm")]
    [InlineData("Unknown", "")]
    public void LightIntensityUnits_gives_the_unit_for_each_light_type(string type, string unit)
    {
        Assert.Equal(unit, LightIntensityUnits.For(type));
    }

    [Fact]
    public void Light_and_camera_rows_follow_the_S03_order_and_names()
    {
        var (_, _, _, light) = InspectorFixture.ComponentOfNew("Light");
        var (_, _, _, camera) = InspectorFixture.ComponentOfNew("Camera");

        // Range は Point と Spot、Spot Angle と Inner Spot Angle は Spot のときだけ出る（visibleIf。FR-RND-03）。Unity の Light と同じ並び
        Assert.Equal(
            ["Type", "Range", "Spot Angle", "Inner Spot Angle", "Color", "Intensity", "Shadow Type", "Depth Bias", "Normal Bias"],
            light.Rows.Select(row => row.Label));
        // Dithering は FR-PP-01 で足した Camera の項目（bool。既定は off。D-DOC-101、25_Inspector.md）
        Assert.Equal(
            [
                "Background Type", "Background Color", "Projection", "Field Of View", "Clipping Planes", "Near Clip Plane",
                "Far Clip Plane", "Volume Mask", "Aperture", "Shutter Speed", "Iso", "Dithering", "Antialiasing",
            ],
            camera.Rows.Select(row => row.Label));
        Assert.True(light.HasEnabledToggle);
        Assert.True(camera.HasEnabledToggle);
    }

    [Fact]
    public void Mesh_filter_and_mesh_renderer_have_a_header_and_the_asset_reference_rows()
    {
        var (_, _, _, filter) = InspectorFixture.ComponentOfNew("MeshFilter");
        var (_, _, _, renderer) = InspectorFixture.ComponentOfNew("MeshRenderer");

        Assert.Equal("Mesh Filter", filter.DisplayName);
        Assert.Equal("Mesh Renderer", renderer.DisplayName);
        // アセット参照の欄と並び（FR-INS-07。D-EDT-27）。Mesh Filter の Mesh は欄 1 つ、Mesh Renderer の Materials は並び
        Assert.Equal("Mesh", Assert.IsType<SDEngine.Editor.Core.Inspector.Fields.AssetReferenceFieldViewModel>(Assert.Single(filter.Rows)).Label);
        var materials = Assert.IsType<SDEngine.Editor.Core.Inspector.Fields.AssetReferenceListFieldViewModel>(Assert.Single(renderer.Rows));
        Assert.Equal("Materials", materials.Label);
        Assert.True(renderer.HasEnabledToggle);
    }
}

internal static class JsonVectorsForTests
{
    public static JsonArray Quaternion(System.Numerics.Quaternion q)
    {
        return new JsonArray(
            JsonValue.Create((double)q.X), JsonValue.Create((double)q.Y), JsonValue.Create((double)q.Z), JsonValue.Create((double)q.W));
    }
}
