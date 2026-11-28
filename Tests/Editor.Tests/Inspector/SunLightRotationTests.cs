using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 時刻による太陽の向きの決定: 停止中は、time と orbitTilt の変更と同じ Undo の項目で、Sun Source の回転も書く。式はランタイム（C++）と同じ。
public class SunLightRotationTests
{
    // Tests/Runtime.Tests/Scene/TimeOfDayMathTests.cpp と同じ表（time、orbitTilt、クォータニオン x y z w）。
    public static readonly TheoryData<float, float, float, float, float, float> Table = new()
    {
        { 0.0f, 35f, 0f, 0.8870108f, 0.4617486f, 0f },
        { 0.125f, 35f, 0.1523740f, 0.8243616f, 0.2630577f, -0.4775047f },
        { 0.25f, 0f, 0f, 0.7071068f, 0f, -0.7071068f },
        { 0.3f, 12.25f, 0.1116882f, -0.6743460f, 0.1042534f, 0.7224365f },
        { 0.5f, 35f, 0.4617486f, 0f, 0f, 0.8870108f },
        { 0.5f, 0f, 0.7071068f, 0f, 0f, 0.7071068f },
        { 0.6f, 35f, 0.3188757f, 0.4078011f, -0.1545294f, 0.8415089f },
        { 0.75f, 35f, 0f, 0.7071068f, 0f, 0.7071068f },
        { 0.8125f, 12.25f, -0.1286534f, 0.7239107f, 0.1404562f, 0.6630789f },
        { 0.95f, -20f, -0.4876102f, 0.3155884f, 0.1946909f, 0.7904022f },
    };

    [Theory]
    [MemberData(nameof(Table))]
    public void World_rotation_matches_the_runtime_table(float time, float tilt, float x, float y, float z, float w)
    {
        var q = SunLightRotation.WorldRotation(time, tilt);
        // クォータニオンは符号が逆でも同じ回転。
        var sign = MathF.Sign(q.X * x + q.Y * y + q.Z * z + q.W * w);
        Assert.Equal(x, sign * q.X, 1e-5f);
        Assert.Equal(y, sign * q.Y, 1e-5f);
        Assert.Equal(z, sign * q.Z, 1e-5f);
        Assert.Equal(w, sign * q.W, 1e-5f);
    }

    private static (SceneDocument Scene, UndoStack Undo, ComponentInspectorViewModel Component) Build()
    {
        var (_, _, undo, schema) = InspectorFixture.Create();
        var scene = SampleScenes.TimeOfDayBasic(schema);
        var data = scene.Find(SampleScenes.ClockId)!.FindComponent("TimeOfDay")!;
        var component = InspectorViewModelBuilder.Build(schema, data, new ComponentEditContext(scene, SampleScenes.ClockId, undo, null));
        return (scene, undo, component);
    }

    private static Quaternion SunLocal(SceneDocument scene) =>
        new TransformView(scene.Find(SampleScenes.SunId)!.FindComponent("Transform")!).LocalRotation;

    private static void AssertSame(Quaternion expected, Quaternion actual)
    {
        Assert.Equal(1f, MathF.Abs(Quaternion.Dot(expected, actual)), 1e-5f);
    }

    [Fact]
    public void Commit_of_time_writes_the_sun_rotation_in_one_undo_item()
    {
        var (scene, undo, component) = Build();
        var before = SunLocal(scene);

        component.Field<FloatFieldViewModel>("time").Commit(0.3f);

        Assert.Equal(1, undo.UndoCount);
        AssertSame(SunLightRotation.WorldRotation(0.3f, 12.25f), SunLocal(scene));
        undo.Undo();
        Assert.Equal(before, SunLocal(scene));
    }

    [Fact]
    public void Commit_of_orbit_tilt_writes_the_sun_rotation_in_one_undo_item()
    {
        var (scene, undo, component) = Build();

        component.Field<FloatFieldViewModel>("orbitTilt").Commit(35f);

        Assert.Equal(1, undo.UndoCount);
        AssertSame(SunLightRotation.WorldRotation(0.8125f, 35f), SunLocal(scene));
    }

    [Fact]
    public void Drag_of_time_ends_in_one_undo_item_with_the_sun_rotation()
    {
        var (scene, undo, component) = Build();
        var time = component.Field<FloatFieldViewModel>("time");

        time.BeginDrag();
        time.Drag(0.4f);
        time.Drag(0.6f);
        time.EndDrag(true);

        Assert.Equal(1, undo.UndoCount);
        AssertSame(SunLightRotation.WorldRotation(0.6f, 12.25f), SunLocal(scene));
    }

    [Fact]
    public void Parent_rotation_is_cancelled_in_the_local_rotation()
    {
        var parentRotation = Quaternion.CreateFromAxisAngle(Vector3.UnitY, 0.7f);
        var world = SunLightRotation.WorldRotation(0.3f, 12.25f);
        var local = SunLightRotation.LocalRotation(0.3f, 12.25f, parentRotation);

        // ランタイムの世界の回転は XMQuaternionMultiply(local, parent) で、Concatenate(local, parent) と同じ順。
        AssertSame(world, Quaternion.Concatenate(local, parentRotation));
    }

    [Fact]
    public void Two_level_parent_with_different_axes_keeps_the_light_pointing_away_from_the_sun()
    {
        var parentWorld = Quaternion.Concatenate(
            Quaternion.CreateFromAxisAngle(Vector3.UnitX, 0.9f), Quaternion.CreateFromAxisAngle(Vector3.UnitY, -0.6f));
        var local = SunLightRotation.LocalRotation(0.3f, 12.25f, parentWorld);
        var world = Quaternion.Concatenate(local, parentWorld);

        var forward = Vector3.Transform(Vector3.UnitZ, world);
        var expected = -SunLightRotation.Direction(0.3f, 12.25f);
        Assert.True((forward - expected).Length() < 1e-4f);
    }
}
