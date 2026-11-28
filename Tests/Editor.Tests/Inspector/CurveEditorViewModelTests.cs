using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Volume;
using Xunit;

namespace SDEngine.Editor.Tests;

public class CurveEditorViewModelTests
{
    private static (VolumeFixtures.Rig Rig, CurveEditorViewModel Row) Open()
    {
        var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        var parameter = rig.Editor.Overrides.Component("TestVolumeAll").Parameter("response");
        parameter.IsOverridden = true;
        return (rig, (CurveEditorViewModel)parameter.ValueRow);
    }

    [Fact]
    public void Add_remove_and_tangent_are_one_undo_step_each()
    {
        var (rig, row) = Open();
        using var _ = rig;
        var start = rig.Undo.UndoCount;
        var before = row.Curve.Keys.Count;

        var index = row.AddKey(0.5, 0.5);
        Assert.True(index >= 0);
        Assert.Equal(before + 1, row.Curve.Keys.Count);
        Assert.Equal(start + 1, rig.Undo.UndoCount);

        row.SetTangent(index, 1, 2);
        Assert.Equal(start + 2, rig.Undo.UndoCount);

        row.RemoveKey(index);
        Assert.Equal(before, row.Curve.Keys.Count);
        Assert.Equal(start + 3, rig.Undo.UndoCount);

        rig.Undo.Undo();
        Assert.Equal(before + 1, row.Curve.Keys.Count);
    }

    [Fact]
    public void A_drag_is_one_undo_step_and_cancel_leaves_none()
    {
        var (rig, row) = Open();
        using var _ = rig;
        var index = row.AddKey(0.5, 0.5);
        var start = rig.Undo.UndoCount;

        row.BeginDrag(index);
        row.DragTo(0.6, 0.6);
        row.DragTo(0.7, 0.8);
        row.EndDrag();
        Assert.Equal(start + 1, rig.Undo.UndoCount);
        Assert.Equal(0.8, row.Curve.Keys[index].Value, 1e-6);

        row.BeginDrag(index);
        row.DragTo(0.4, 0.2);
        row.CancelDrag();
        Assert.Equal(start + 1, rig.Undo.UndoCount);
        Assert.Equal(0.8, row.Curve.Keys[index].Value, 1e-6);
    }

    [Fact]
    public void Edited_curve_survives_save_and_reload_with_equal_bytes()
    {
        var (rig, row) = Open();
        using var _ = rig;
        var a = row.AddKey(0.3, 0.7);
        var b = row.AddKey(0.6, 0.1);
        row.BeginDrag(a);
        row.DragTo(0.35, 1.0 / 3.0);
        row.EndDrag();
        row.SetTangent(b, 1.0 / 3.0, 2.0 / 3.0);
        row.BeginTangentDrag();
        row.DragTangentTo(new CurveViewTransform(100, 100, (0, 1), (0, 1)), 80, 20);
        row.EndDrag();
        row.RemoveKey(a);

        var bytes = VolumeProfileSerializer.Write(rig.Profile);
        var reloaded = VolumeProfileSerializer.Read(bytes, rig.Schema);

        Assert.Equal(bytes, VolumeProfileSerializer.Write(reloaded));
        var original = rig.Profile.Find("TestVolumeAll")!.Parameters["response"].Value;
        var again = reloaded.Find("TestVolumeAll")!.Parameters["response"].Value;
        Assert.True(System.Text.Json.Nodes.JsonNode.DeepEquals(original, again));
    }

    [Fact]
    public void Hue_curves_are_forced_to_loop_and_others_are_not()
    {
        var schema = VolumeFixtures.CreateSchema(overrides => overrides.Add(System.Text.Json.Nodes.JsonNode.Parse(
            """
            { "category": "Post-processing", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "ColorCurves", "fields": [
              { "default": { "override": false, "value": { "keys": [], "preInfinity": 2, "postInfinity": 2 } }, "ftype": "curve", "meta": {}, "name": "master" },
              { "default": { "override": false, "value": { "keys": [], "preInfinity": 2, "postInfinity": 2 } }, "ftype": "curve", "meta": {}, "name": "hueVsHue" } ] }
            """)));
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath, schema: schema);
        rig.Undo.Execute(VolumeProfileCommands.AddComponent(rig.Profile, "ColorCurves"));
        var component = rig.Editor.Overrides.Component("ColorCurves");
        var hue = component.Parameter("hueVsHue");
        var master = component.Parameter("master");
        hue.IsOverridden = true;
        master.IsOverridden = true;
        var hueRow = (CurveEditorViewModel)hue.ValueRow;
        var masterRow = (CurveEditorViewModel)master.ValueRow;

        hueRow.AddKey(0.1, 0.2);
        hueRow.AddKey(0.9, 0.8);
        masterRow.AddKey(0.1, 0.2);
        masterRow.AddKey(0.9, 0.8);

        var written = rig.Profile.Find("ColorCurves")!.Parameters;
        Assert.Equal(4L, (long)written["hueVsHue"].Value!["preInfinity"]!);
        Assert.Equal(4L, (long)written["hueVsHue"].Value!["postInfinity"]!);
        Assert.Equal(2L, (long)written["master"].Value!["preInfinity"]!);
        Assert.NotEqual(masterRow.Curve.Evaluate(0.02), hueRow.Curve.Evaluate(0.02), 3);
        Assert.True(ColorCurvesEditorViewModel.IsLoop("hueVsSat"));
        Assert.False(ColorCurvesEditorViewModel.IsLoop("master"));
    }

    [Fact]
    public void Hit_test_finds_the_key_within_the_radius()
    {
        var (rig, row) = Open();
        using var _ = rig;
        var index = row.AddKey(0.5, 0.5);
        var view = new CurveViewTransform(100, 100, (0, 1), (0, 1));

        Assert.Equal(index, row.HitTest(view, 50 + 2, 50 - 2));
        Assert.Equal(-1, row.HitTest(view, 50 + 30, 50));
    }
}
