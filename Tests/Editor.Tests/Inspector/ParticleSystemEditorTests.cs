using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Particle System の Inspector: 部分のオンとオフと折りたたみ、値の決め方、構造体の中の値の編集。</summary>
public sealed class ParticleSystemEditorTests
{
    private static readonly (string Label, string? Toggle, string[] Fields)[] Expected =
    [
        ("Particle System", null,
        [
            "duration", "looping", "prewarm", "startDelay", "startLifetime", "startSpeed", "startSize", "startRotation", "startColor",
            "gravityModifier", "simulationSpace", "simulationSpeed", "deltaTime", "scalingMode", "playOnAwake", "maxParticles",
            "stopAction", "autoRandomSeed", "randomSeed",
        ]),
        ("Emission", "emissionEnabled", ["rateOverTime", "rateOverDistance", "bursts"]),
        ("Shape", "shapeEnabled",
        [
            "shapeType", "shapeAngle", "shapeRadius", "shapeRadiusThickness", "shapeArc", "shapePosition", "shapeRotation", "shapeScale",
        ]),
        ("Velocity over Lifetime", "velocityOverLifetimeEnabled",
        [
            "velocityOverLifetimeX", "velocityOverLifetimeY", "velocityOverLifetimeZ", "velocityOverLifetimeSpace",
        ]),
        ("Limit Velocity over Lifetime", "limitVelocityOverLifetimeEnabled",
        [
            "limitVelocitySpeed", "limitVelocityDampen", "limitVelocityDrag", "limitVelocityMultiplyDragBySize",
            "limitVelocityMultiplyDragByVelocity",
        ]),
        ("Force over Lifetime", "forceOverLifetimeEnabled",
        [
            "forceOverLifetimeX", "forceOverLifetimeY", "forceOverLifetimeZ", "forceOverLifetimeSpace", "forceOverLifetimeRandomized",
        ]),
        ("Color over Lifetime", "colorOverLifetimeEnabled", ["colorOverLifetime"]),
        ("Size over Lifetime", "sizeOverLifetimeEnabled", ["sizeOverLifetime"]),
        ("Rotation over Lifetime", "rotationOverLifetimeEnabled", ["rotationOverLifetime"]),
        ("Noise", "noiseEnabled", ["noiseStrength", "noiseFrequency", "noiseOctaves", "noiseDamping"]),
        ("Collision", "collisionEnabled",
        [
            "collisionType", "collisionPlanes", "collisionDampen", "collisionBounce", "collisionLifetimeLoss",
            "collisionRadiusScale", "collisionCollidesWith", "collisionSendMessages",
        ]),
        ("Sub Emitters", "subEmittersEnabled", ["subEmitters"]),
        ("Texture Sheet Animation", "textureSheetAnimationEnabled",
        [
            "textureSheetTilesX", "textureSheetTilesY", "textureSheetFrameOverTime", "textureSheetStartFrame", "textureSheetCycles",
        ]),
    ];

    [Fact]
    public void EachSection_TogglesItsOwnField_AndOneUndoRestoresIt()
    {
        using var rig = new ParticleFixture();
        foreach (var (label, toggle, _) in Expected.Where(section => section.Toggle is not null))
        {
            var section = rig.Editor.Sections.Single(candidate => candidate.Label == label);
            var before = Snapshot(rig.Data);
            var on = section.Toggle!.Value;

            section.Toggle.Value = !on;

            Assert.Equal([toggle!], Snapshot(rig.Data).Where(pair => before[pair.Key] != pair.Value).Select(pair => pair.Key));
            // オフでも、下の欄は編集できる。
            Assert.All(section.Rows, row => Assert.True(row.IsEnabled));
            rig.Undo.Undo();
            Assert.Equal(before, Snapshot(rig.Data));
            Assert.Equal(on, section.Toggle.Value);
        }
    }

    [Fact]
    public void Collapsing_DoesNotChangeTheScene()
    {
        using var rig = new ParticleFixture();
        // 未保存の印は、シーンの変更の通知で付く。
        var changes = 0;
        rig.Scene.Changed += (_, _) => ++changes;
        var before = Snapshot(rig.Data);
        foreach (var section in rig.Editor.Sections)
        {
            Assert.True(section.IsExpanded);
            section.IsExpanded = false;
            Assert.False(section.IsExpanded);
        }
        Assert.Equal(0, changes);
        Assert.False(rig.Undo.CanUndo);
        Assert.Equal(before, Snapshot(rig.Data));
    }

    [Fact]
    public void EveryField_AppearsOnce_InTheOrderOfTheTable()
    {
        using var rig = new ParticleFixture();
        Assert.Equal(Expected.Select(section => section.Label), rig.Editor.Sections.Select(section => section.Label));
        foreach (var (expected, actual) in Expected.Zip(rig.Editor.Sections))
        {
            Assert.Equal(expected.Toggle, actual.Toggle?.Name);
            Assert.Equal(expected.Fields, actual.Rows.Select(row => row.Name));
        }
        var shown = rig.Editor.Sections.SelectMany(section => section.Rows.Select(row => row.Name).Concat(section.Toggle is { } toggle ? [toggle.Name] : []));
        Assert.Equal(
            ParticleFixture.Schema.FindComponent(ParticleFixture.TypeName)!.Fields.Select(field => field.Name).Where(name => name != "enabled").Order(),
            shown.Order());
    }

    [Fact]
    public void NumberModes_ShowTheirFields_AndKeepTheOtherValues()
    {
        using var rig = new ParticleFixture(data => ParticleFixture.Set(
            data, "startSize", ("scalar", 3.0), ("minScalar", 1.0),
            ("maxCurve", ParticleFixture.CurveOf(0, 1)), ("minCurve", ParticleFixture.CurveOf(1, 0))));
        AssertModes(rig, rig.Curve("startSize"),
        [
            ("Constant", ["scalar"]),
            ("TwoConstants", ["minScalar", "scalar"]),
            ("Curve", ["scalar", "maxCurve"]),
            ("TwoCurves", ["scalar", "minCurve", "maxCurve"]),
            ("Constant", ["scalar"]),
        ]);
    }

    [Fact]
    public void ColorModes_ShowTheirFields_AndKeepTheOtherValues()
    {
        using var rig = new ParticleFixture(data => ParticleFixture.Set(
            data, "startColor", ("maxColor", new JsonArray(1.0, 0.0, 0.0, 1.0)), ("minColor", new JsonArray(0.0, 0.0, 1.0, 1.0)),
            ("maxGradient", ParticleFixture.GradientOf(0, 1)), ("minGradient", ParticleFixture.GradientOf(1, 0))));
        AssertModes(rig, rig.Color("startColor"),
        [
            ("Color", ["maxColor"]),
            ("Gradient", ["maxGradient"]),
            ("TwoColors", ["minColor", "maxColor"]),
            ("TwoGradients", ["minGradient", "maxGradient"]),
            ("RandomColor", ["maxGradient"]),
            ("Color", ["maxColor"]),
        ]);
    }

    [Theory]
    [InlineData("Curve", new[] { "maxCurve" })]
    [InlineData("TwoCurves", new[] { "maxCurve", "minCurve" })]
    public void AModeWithEmptyCurves_GetsTheInitialKeys_InOneUndo(string mode, string[] filled)
    {
        using var rig = new ParticleFixture(data => ParticleFixture.Set(data, "startSize", ("scalar", 3.0)));
        var before = rig.Json("startSize");

        rig.Curve("startSize").Mode = mode;

        var value = rig.Data.Get("startSize")!;
        foreach (var name in new[] { "maxCurve", "minCurve" })
        {
            CurveKey[] expected = filled.Contains(name) ? [new(0, 1, 0, 0), new(1, 1, 0, 0)] : [];
            Assert.Equal(expected, AnimationCurveData.FromJson(value[name]).Keys);
        }
        Assert.Equal(3f, ParticleFixture.Number(value["scalar"]));
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json("startSize"));
        Assert.Equal("Constant", rig.Curve("startSize").Mode);
        Assert.False(rig.Undo.CanUndo);
    }

    [Theory]
    [InlineData("Gradient", new[] { "maxGradient" })]
    [InlineData("TwoGradients", new[] { "maxGradient", "minGradient" })]
    [InlineData("RandomColor", new[] { "maxGradient" })]
    public void AModeWithEmptyGradients_GetsTheInitialKeys_InOneUndo(string mode, string[] filled)
    {
        using var rig = new ParticleFixture();
        var before = rig.Json("startColor");

        rig.Color("startColor").Mode = mode;

        foreach (var name in new[] { "maxGradient", "minGradient" })
        {
            var gradient = GradientData.FromJson(rig.Data.Get("startColor")![name]);
            GradientColorKey[] colors = filled.Contains(name) ? [new(0, 1, 1, 1), new(1, 1, 1, 1)] : [];
            GradientAlphaKey[] alphas = filled.Contains(name) ? [new(0, 1), new(1, 1)] : [];
            Assert.Equal(colors, gradient.ColorKeys);
            Assert.Equal(alphas, gradient.AlphaKeys);
        }
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json("startColor"));
        Assert.Equal("Color", rig.Color("startColor").Mode);
        Assert.False(rig.Undo.CanUndo);
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void AGradientWithKeysOnOneSideOnly_IsNotChangedByTheMode(bool hasColorKeys)
    {
        var oneSide = hasColorKeys
            ? new GradientData([new(0.25f, 1, 0, 0)], [])
            : new GradientData([], [new(0.25f, 0.5f)]);
        using var rig = new ParticleFixture(data => ParticleFixture.Set(data, "startColor", ("maxGradient", oneSide.ToJson())));
        var before = rig.Data.Get("startColor")!["maxGradient"]!.ToJsonString();

        foreach (var mode in new[] { "Gradient", "TwoGradients", "RandomColor" })
        {
            rig.Color("startColor").Mode = mode;
            Assert.Equal(before, rig.Data.Get("startColor")!["maxGradient"]!.ToJsonString());
        }
    }

    [Fact]
    public void ColorFields_EditTheAlpha()
    {
        using var rig = new ParticleFixture(data => ParticleFixture.Set(
            data, "startColor", ("maxColor", new JsonArray(1.0, 0.0, 0.0, 1.0)), ("minColor", new JsonArray(0.0, 0.0, 1.0, 1.0))));
        var row = rig.Color("startColor");
        var max = row.Row<ColorFieldViewModel>("maxColor");
        var min = row.Row<ColorFieldViewModel>("minColor");
        Assert.Equal(["R", "G", "B", "A"], max.Components.Select(component => component.Label));
        Assert.Equal(["R", "G", "B", "A"], min.Components.Select(component => component.Label));

        max.Components[3].Value = 0.5f;
        row.Mode = "TwoColors";
        min.Components[3].Value = 0.25f;

        Assert.Equal([1, 0, 0, 0.5f], Floats(rig, "maxColor"));
        Assert.Equal([0, 0, 1, 0.25f], Floats(rig, "minColor"));
        rig.Undo.Undo();
        Assert.Equal([0, 0, 1, 1], Floats(rig, "minColor"));
        rig.Undo.Undo();
        rig.Undo.Undo();
        Assert.Equal([1, 0, 0, 1], Floats(rig, "maxColor"));
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void AFieldWithoutAStoredValue_CannotBeEdited()
    {
        using var rig = new ParticleFixture(omit: "startSize");
        var size = rig.Curve("startSize");
        var scalar = size.Row<FloatFieldViewModel>("scalar");
        var shown = scalar.Value;
        Assert.False(scalar.IsEnabled);

        scalar.Value = 2f;
        scalar.BeginDrag();
        scalar.Drag(4f);
        scalar.EndDrag(commit: true);
        size.Mode = "Curve";

        Assert.Equal(shown, scalar.Value);
        Assert.Equal("Constant", size.Mode);
        Assert.False(rig.Data.Values.ContainsKey("startSize"));
        Assert.False(rig.Undo.CanUndo);

        var lifetime = rig.Curve("startLifetime").Row<FloatFieldViewModel>("scalar");
        Assert.True(lifetime.IsEnabled);
        lifetime.Value = 2f;
        Assert.Equal(2f, ParticleFixture.Number(rig.Data.Get("startLifetime")!["scalar"]));
        rig.Undo.Undo();
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void AnInnerValue_ChangesAlone_AndACurveDragIsOneUndo()
    {
        using var rig = new ParticleFixture(data => ParticleFixture.Set(
            data, "startLifetime", ("minScalar", 1.5), ("maxCurve", ParticleFixture.CurveOf(0.25, 0.75))));
        var before = rig.Data.Get("startLifetime")!.DeepClone();
        var scalar = rig.Curve("startLifetime").Row<FloatFieldViewModel>("scalar");
        var start = scalar.Value;

        scalar.Value = 2f;

        var after = rig.Data.Get("startLifetime")!;
        Assert.Equal(2f, ParticleFixture.Number(after["scalar"]));
        Assert.All(["minMaxState", "minScalar", "maxCurve", "minCurve"], name => Assert.Equal(before[name]!.ToJsonString(), after[name]!.ToJsonString()));
        rig.Undo.Undo();
        Assert.Equal(start, scalar.Value);

        var beforeCurve = rig.Json("sizeOverLifetime");
        var curve = rig.Curve("sizeOverLifetime").Row<CurveEditorViewModel>("maxCurve");
        curve.BeginDrag(1);
        curve.DragTo(0.9, 0.8);
        curve.DragTo(0.8, 0.6);
        curve.DragTo(0.7, 0.4);
        // 途中の値も、シーンに入る（ランタイムに送るため）。
        Assert.Equal((float)0.4, (float)AnimationCurveData.FromJson(rig.Data.Get("sizeOverLifetime")!["maxCurve"]).Keys[1].Value);
        curve.EndDrag();
        rig.Undo.Undo();
        Assert.Equal(beforeCurve, rig.Json("sizeOverLifetime"));
        Assert.Equal(1, curve.Curve.Keys[1].Value);
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void AnInnerValue_OnAPrefabInstance_IsRecordedAndSurvivesSaveAndLoad()
    {
        using var context = PrefabTestContext.WithInstance(
            "Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, ParticleFixture.TypeName));
        var editor = ParticleFixture.EditorOf(context.InspectorFor("Box"));
        var row = editor.Row<MinMaxCurveRowViewModel>("startLifetime");
        Assert.False(row.IsPrefabOverridden);

        row.Row<FloatFieldViewModel>("scalar").Value = 2f;

        Assert.True(row.IsPrefabOverridden);
        Assert.Contains(context.Instance("Box").Modifications, modification => modification.PropertyPath == "m_StartLifetime");
        var loaded = context.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Box").FindComponent(ParticleFixture.TypeName)!;
        Assert.Equal(2f, ParticleFixture.Number(loaded.Get("startLifetime")!["scalar"]));
    }

    [Fact]
    public void ValuesThatFitOneLine_AreInline_AndCurvesAndGradientsAreBelow()
    {
        using var rig = new ParticleFixture();
        void AssertPlaces(MinMaxRowViewModel row, string mode, string[] inline, string[] below)
        {
            row.Mode = mode;
            Assert.Equal(inline, row.InlineRows.Select(inner => inner.Name));
            Assert.Equal(below, row.BelowRows.Select(inner => inner.Name));
        }

        var size = rig.Curve("startSize");
        Assert.Equal(["scalar"], size.InlineRows.Select(inner => inner.Name));
        Assert.Empty(size.BelowRows);
        AssertPlaces(size, "TwoConstants", ["minScalar", "scalar"], []);
        AssertPlaces(size, "Curve", ["scalar"], ["maxCurve"]);
        AssertPlaces(size, "TwoCurves", ["scalar"], ["minCurve", "maxCurve"]);

        var color = rig.Color("startColor");
        Assert.Equal(["maxColor"], color.InlineRows.Select(inner => inner.Name));
        Assert.Empty(color.BelowRows);
        AssertPlaces(color, "TwoColors", ["minColor", "maxColor"], []);
        AssertPlaces(color, "Gradient", [], ["maxGradient"]);
        AssertPlaces(color, "TwoGradients", [], ["minGradient", "maxGradient"]);

        rig.Undo.Undo();
        Assert.Equal(["maxGradient"], color.BelowRows.Select(inner => inner.Name));
    }

    private static void AssertModes(ParticleFixture rig, MinMaxRowViewModel row, (string Mode, string[] Fields)[] steps)
    {
        var history = new List<string> { rig.Json(row.Name) };
        Assert.Equal(steps[0].Mode, row.Mode);
        Assert.Equal(steps[0].Fields, row.Rows.Select(inner => inner.Name));
        foreach (var (mode, fields) in steps.Skip(1))
        {
            var before = rig.Data.Get(row.Name)!.DeepClone().AsObject();
            row.Mode = mode;
            Assert.Equal(fields, row.Rows.Select(inner => inner.Name));
            before["minMaxState"] = mode;
            Assert.Equal(before.ToJsonString(), rig.Json(row.Name));
            history.Add(rig.Json(row.Name));
        }
        for (var index = steps.Length - 2; index >= 0; index--)
        {
            rig.Undo.Undo();
            Assert.Equal(history[index], rig.Json(row.Name));
            Assert.Equal(steps[index].Fields, row.Rows.Select(inner => inner.Name));
        }
        Assert.False(rig.Undo.CanUndo);
    }

    private static Dictionary<string, string?> Snapshot(ComponentData data)
    {
        return data.Values.ToDictionary(pair => pair.Key, pair => pair.Value?.ToJsonString());
    }

    private static float[] Floats(ParticleFixture rig, string name)
    {
        return [.. rig.Data.Get("startColor")![name]!.AsArray().Select(ParticleFixture.Number)];
    }
}
