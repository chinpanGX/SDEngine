using System.Globalization;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Prefab のインスタンスの編集を上書きとして記録する（値、コンポーネントの追加と削除、Undo、Inspector の行の太字の状態）。</summary>
public sealed class PrefabOverridesTests
{
    private const string Lamp = "TestLamp";

    [Fact]
    public void EditingInstancePosition_RecordsOverride_UndoRemoves()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");

        ctx.Edit("Box", "Transform", "localPosition.0", 3f);

        Assert.Equal("3", ctx.Instance("Box").Modifications.Single(m => m.PropertyPath == "m_LocalPosition.x").Value);
        ctx.Undo.Undo();
        Assert.DoesNotContain(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
        ctx.Undo.Redo();
        Assert.Contains(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
    }

    // 成分だけを書く編集（道の終わりが番号）も、そのフィールドの上書きとして見える。
    [Theory]
    [InlineData("Light", "color.1", "color", "m_Color.g")]
    [InlineData("BoxCollider", "center.0", "center", "m_Center.x")]
    [InlineData("RectTransform", "anchoredPosition.0", "anchoredPosition.x", "m_AnchoredPosition.x")]
    public void EditingOneElement_IsSeenAsTheFieldOverride(string typeName, string path, string shownAs, string propertyPath)
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, typeName));
        Assert.False(PrefabOverrides.IsOverridden(ctx.Entity("Box"), typeName, shownAs));

        ctx.Edit("Box", typeName, path, 0.25f);

        Assert.Equal("0.25", ctx.Instance("Box").Modifications.Single(m => m.PropertyPath == propertyPath).Value);
        Assert.True(PrefabOverrides.IsOverridden(ctx.Entity("Box"), typeName, shownAs));
    }

    [Fact]
    public void OnlyOverriddenRow_IsBold()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var rows = ctx.InspectorFor("Box").Components.Single(c => c.TypeName == "Transform").Rows.OfType<TransformVectorRowViewModel>().ToList();
        var position = rows.Single(r => r.FieldName == "localPosition");
        var scale = rows.Single(r => r.FieldName == "localScale");
        Assert.False(position.IsPrefabOverridden);
        var notified = false;
        position.PropertyChanged += (_, e) => notified |= e.PropertyName == nameof(InspectorRowViewModel.IsPrefabOverridden);

        // Inspector の欄は、ベクトルをまとめて書く。変えた要素だけが上書きになる。
        position.X.Commit(3f);

        Assert.True(position.IsPrefabOverridden);
        Assert.True(notified);
        Assert.False(scale.IsPrefabOverridden);
        Assert.Contains(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
        Assert.DoesNotContain(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.y");
        ctx.Undo.Undo();
        Assert.False(position.IsPrefabOverridden);
    }

    [Fact]
    public void FieldRow_IsBold_OnlyForOverriddenField()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Lamp));
        var rows = ctx.InspectorFor("Box").Components.Single(c => c.TypeName == Lamp).Rows.OfType<FieldRowViewModel>().ToList();
        var intensity = rows.Single(r => r.Name == "intensity");
        var notified = false;
        intensity.PropertyChanged += (_, e) => notified |= e.PropertyName == nameof(InspectorRowViewModel.IsPrefabOverridden);

        ctx.Edit("Box", Lamp, "intensity", 2.5f);

        Assert.Equal("2.5", ctx.Instance("Box").Modifications.Single(m => m.PropertyPath == "m_Intensity").Value);
        Assert.True(intensity.IsPrefabOverridden);
        Assert.True(notified);
        Assert.False(rows.Single(r => r.Name == "spotAngle").IsPrefabOverridden);
    }

    [Fact]
    public void SettingBackToThePrefabValue_KeepsTheOverride()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var original = ctx.Entity("Box").FindComponent("Transform")!.Get("localPosition")![0]!.DeepClone();

        ctx.Edit("Box", "Transform", "localPosition.0", 3f);
        ctx.Edit("Box", "Transform", "localPosition.0", original);

        Assert.Single(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
    }

    [Fact]
    public void MergedEdits_UndoRemovesTheOverrideAtOnce()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;

        // ドラッグの間の続けての変更は、1 つの項目にまとまる。
        var drag = ctx.Undo.BeginTransaction("Drag");
        drag.Apply(SetFieldsCommand.Create(ctx.Scene, id, "Transform", ("localPosition.0", 3f)));
        drag.Apply(SetFieldsCommand.Create(ctx.Scene, id, "Transform", ("localPosition.0", 4f)));
        drag.Commit();

        Assert.Equal("4", ctx.Instance("Box").Modifications.Single(m => m.PropertyPath == "m_LocalPosition.x").Value);
        ctx.Undo.Undo();
        Assert.DoesNotContain(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_LocalPosition.x");
        ctx.Undo.Redo();
        Assert.Equal("4", ctx.Instance("Box").Modifications.Single(m => m.PropertyPath == "m_LocalPosition.x").Value);
    }

    [Fact]
    public void ColorAndName_UseTheFilePaths()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, "Light"));
        var instance = ctx.Instance("Box");

        ctx.Edit("Box", "Light", "color.1", 0.5f);
        ctx.Edit("Box", EntityInfoView.TypeName, "name", "Crate");

        Assert.Equal("0.5", instance.Modifications.Single(m => m.PropertyPath == "m_Color.g").Value);
        Assert.Equal("Crate", instance.Modifications.Single(m => m.PropertyPath == "m_Name").Value);
    }

    [Fact]
    public void Overrides_SurviveSaveAndLoad()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Lamp));

        ctx.Edit("Box", "Transform", "localPosition.0", 3f);
        ctx.Edit("Box", Lamp, "intensity", 2.5f);
        ctx.Edit("Box", EntityInfoView.TypeName, "name", "Crate: 1");

        var loaded = ctx.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Crate: 1");
        Assert.Equal(3, Number(loaded.FindComponent("Transform")!.Get("localPosition")![0]));
        Assert.Equal(2.5, Number(loaded.FindComponent(Lamp)!.Get("intensity")));
    }

    [Fact]
    public void EditingAnOrdinaryEntity_RecordsNothing()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var before = ctx.Instance("Box").Modifications.Count;

        ctx.Edit("Ground", "Transform", "localPosition.0", 3f);

        Assert.Null(ctx.Entity("Ground").PrefabLink);
        Assert.Equal(before, ctx.Instance("Box").Modifications.Count);
    }

    private const string Particle = SampleScenes.ParticleValuesType;

    private static EntityData ReloadedBox(PrefabTestContext ctx)
    {
        return ctx.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Box");
    }

    [Fact]
    public void MinMaxCurveAndGradient_AreRestoredFromTheFile()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Particle));
        var amount = SampleScenes.MinMaxCurveJson("TwoConstants", 3, 1);
        var ramp = SampleScenes.GradientJson(
            SDEngine.Editor.Core.Assets.GradientMode.Fixed, [(0, 1, 0, 0), (1, 0, 0, 1)], [(0, 1), (1, 0.5)]);
        var fade = SampleScenes.CurveJson(2, 2, (0, 0, 0, 1), (0.5, 1, 0, 0), (1, 0, -1, 0));

        ctx.Edit("Box", Particle, "amount", amount.DeepClone());
        ctx.Edit("Box", Particle, "ramp", ramp.DeepClone());
        ctx.Edit("Box", Particle, "fade", fade.DeepClone());

        // 値の全体を、1 行の {...} で書く。
        foreach (var path in new[] { "m_Amount", "m_Ramp", "m_Fade" })
        {
            var value = ctx.Instance("Box").Modifications.Single(m => m.PropertyPath == path).Value;
            Assert.StartsWith("{", value);
            Assert.DoesNotContain("\n", value);
        }
        var loaded = ReloadedBox(ctx).FindComponent(Particle)!;
        Assert.True(JsonNode.DeepEquals(amount, loaded.Get("amount")));
        Assert.True(JsonNode.DeepEquals(ramp, loaded.Get("ramp")));
        Assert.True(JsonNode.DeepEquals(fade, loaded.Get("fade")));
    }

    [Fact]
    public void BrokenStructValue_IsNotApplied()
    {
        var nineKeys = JsonNode.Parse(File.ReadAllText(SampleScenes.ParticleDataPath("gradient_invalid.json")))!["gradients"]![0]!;
        Assert.Equal("color_count_9", nineKeys["name"]!.GetValue<string>());
        (string Path, string Value)[] broken =
        [
            ("m_Amount", "{scalar: x}"),
            ("m_Amount", "{foo: 1}"),
            ("m_Amount", "{scalar: 1"),
            // 字句の誤りは、構文の誤りとは別の例外になる。
            ("m_Amount", "{scalar: @x}"),
            ("m_Amount", "{scalar: \"1}"),
            // 値の全体は、1 行の 1 つの {...}。ランタイムと同じ値だけを当てる。
            ("m_Amount", "{scalar: 1,\n minScalar: 2}"),
            ("m_Amount", "{scalar: 1} x"),
            ("m_Amount", "{scalar: 1}}"),
            ("m_Amount", "scalar: 1"),
            ("m_Ramp", nineKeys["yaml"]!.GetValue<string>()),
            // 中の 1 つだけの上書きは、当てない。
            ("m_Amount.scalar", "9"),
        ];
        foreach (var (path, value) in broken)
        {
            using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Particle));
            var original = ctx.Entity("Box").FindComponent(Particle)!;
            var (amount, ramp) = (original.Get("amount")!.DeepClone(), original.Get("ramp")!.DeepClone());
            ctx.Edit("Box", Particle, "amount", SampleScenes.MinMaxCurveJson("Constant", 7));
            var modifications = ctx.Instance("Box").Modifications;
            var index = modifications.FindIndex(m => m.PropertyPath == "m_Amount");
            modifications[index] = modifications[index] with { PropertyPath = path, Value = value };

            // シーンは読める。値は元の Prefab のまま。上書きは一覧に残る。
            var loaded = ReloadedBox(ctx);
            Assert.True(JsonNode.DeepEquals(amount, loaded.FindComponent(Particle)!.Get("amount")), value);
            Assert.True(JsonNode.DeepEquals(ramp, loaded.FindComponent(Particle)!.Get("ramp")), value);
            Assert.Contains(loaded.PrefabLink!.Instance.Modifications, m => m.PropertyPath == path && m.Value == value);
        }
    }

    [Fact]
    public void AddingAParticleSystem_OnAnInstance_RecordsBoth()
    {
        string[] types = ["ParticleSystem", "ParticleSystemRenderer"];
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;
        var before = ctx.Instance("Box").AddedComponents.ToList();

        ctx.Undo.Execute(new AddComponentCommand(ctx.Scene, id, PrefabTestContext.Schema, "ParticleSystem"));

        Assert.All(types, type => Assert.True(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), type), type));
        // 両方を記録していないと、保存で Renderer が消える。
        var loaded = ctx.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Box");
        Assert.All(types, type => Assert.NotNull(loaded.FindComponent(type)));

        ctx.Undo.Undo();
        Assert.All(types, type => Assert.Null(ctx.Entity("Box").FindComponent(type)));
        Assert.All(types, type => Assert.False(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), type), type));
        Assert.Equal(before, ctx.Instance("Box").AddedComponents);

        ctx.Undo.Redo();
        Assert.All(types, type => Assert.NotNull(ctx.Entity("Box").FindComponent(type)));
        Assert.All(types, type => Assert.True(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), type), type));
    }

    [Fact]
    public void AddingAComponent_IsRecorded_AndSurvivesSaveAndLoad()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;

        ctx.Undo.Execute(new AddComponentCommand(ctx.Scene, id, PrefabTestContext.Schema, Lamp));
        ctx.Edit("Box", Lamp, "intensity", 2.5f);

        Assert.True(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), Lamp));
        Assert.True(ctx.InspectorFor("Box").Components.Single(c => c.TypeName == Lamp).IsAddedToPrefab);
        // 足したコンポーネントは中身ごと書くので、値の上書きには入れない。
        Assert.DoesNotContain(ctx.Instance("Box").Modifications, m => m.PropertyPath == "m_Intensity");
        var loaded = ctx.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Box");
        Assert.Equal(2.5, Number(loaded.FindComponent(Lamp)!.Get("intensity")));

        ctx.Undo.Undo();
        ctx.Undo.Undo();
        Assert.False(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), Lamp));
    }

    [Fact]
    public void RemovingAComponent_IsRecorded_UndoRemoves()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", null, ComponentData.CreateDefault(PrefabTestContext.Schema, Lamp));
        var id = ctx.Entity("Box").Id;

        ctx.Undo.Execute(new RemoveComponentCommand(ctx.Scene, id, Lamp));

        Assert.Single(ctx.Instance("Box").RemovedComponents);
        Assert.Null(ctx.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Box").FindComponent(Lamp));
        ctx.Undo.Undo();
        Assert.Empty(ctx.Instance("Box").RemovedComponents);
    }

    [Fact]
    public void RemovingAnAddedComponent_LeavesNoRecord()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var id = ctx.Entity("Box").Id;

        ctx.Undo.Execute(new AddComponentCommand(ctx.Scene, id, PrefabTestContext.Schema, Lamp));
        ctx.Undo.Execute(new RemoveComponentCommand(ctx.Scene, id, Lamp));

        Assert.False(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), Lamp));
        Assert.Empty(ctx.Instance("Box").RemovedComponents);
        ctx.Undo.Undo();
        Assert.True(PrefabOverrides.IsAddedComponent(ctx.Entity("Box"), Lamp));
    }

    [Fact]
    public void ChildAddedUnderAnInstance_IsAnAddedChild()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", "Lid");

        ctx.Add("Extra", "Box");

        Assert.True(PrefabOverrides.IsAddedChild(ctx.Entity("Extra"), ctx.Entity("Box")));
        Assert.False(PrefabOverrides.IsAddedChild(ctx.Entity("Lid"), ctx.Entity("Box")));
        Assert.False(PrefabOverrides.IsAddedChild(ctx.Entity("Box"), null));
        // Hierarchy の行の印。
        Assert.True(ctx.Row("Extra").IsAddedToPrefab);
        Assert.False(ctx.Row("Lid").IsAddedToPrefab);
        Assert.False(ctx.Row("Ground").IsAddedToPrefab);
    }

    private static double Number(JsonNode? node)
    {
        return double.Parse(node!.ToJsonString(), CultureInfo.InvariantCulture);
    }
}
