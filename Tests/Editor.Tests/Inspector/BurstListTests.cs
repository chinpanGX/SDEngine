using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Bursts の行を、足す、消す、変える。</summary>
public sealed class BurstListTests
{
    // 時刻が 1、2、3 の 3 行。
    private static ParticleFixture Make()
    {
        return new ParticleFixture(data =>
        {
            var burst = ParticleFixture.Schema.FindComponent(ParticleFixture.TypeName)!.FindField("bursts")!.Element!.DefaultValue!;
            var bursts = new JsonArray();
            for (var time = 1; time <= 3; time++)
            {
                var item = burst.DeepClone();
                item["time"] = (double)time;
                bursts.Add(item);
            }
            data.Set("bursts", bursts);
        });
    }

    private static BurstListViewModel Bursts(ParticleFixture rig) => rig.Editor.Row<BurstListViewModel>("bursts");

    [Fact]
    public void AddedBurst_HasTheDefaults_AndOneUndoRemovesIt()
    {
        using var rig = Make();
        var list = Bursts(rig);

        list.AddCommand.Execute(null);

        Assert.Equal(4, list.Bursts.Count);
        var added = list.Bursts[3];
        Assert.Equal(0f, added.Time.Value);
        Assert.Equal("Constant", added.Count.Mode);
        Assert.Equal(30f, added.Count.Row<FloatFieldViewModel>("scalar").Value);
        Assert.Equal(1, added.Cycles.Value);
        Assert.Equal(0.01f, added.Interval.Value);
        Assert.Equal(1f, added.Probability.Value);
        rig.Undo.Undo();
        Assert.Equal(3, list.Bursts.Count);
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void RemovingTheSecondBurst_KeepsTheOthers_AndOneUndoRestoresIt()
    {
        using var rig = Make();
        var list = Bursts(rig);
        var before = rig.Json("bursts");

        list.Bursts[1].RemoveCommand.Execute(null);

        Assert.Equal([1f, 3f], list.Bursts.Select(burst => burst.Time.Value));
        Assert.Equal([1f, 3f], Times(rig));
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json("bursts"));
        Assert.Equal([1f, 2f, 3f], list.Bursts.Select(burst => burst.Time.Value));
        // 作り直した行も、自分の番号に書く。
        list.Bursts[2].Time.Value = 9f;
        Assert.Equal([1f, 2f, 9f], Times(rig));
    }

    [Fact]
    public void EachEdit_ChangesOnlyItsOwnValue_InOneUndo()
    {
        using var rig = Make();
        var burst = Bursts(rig).Bursts[1];
        AssertEdit(rig, "time", () => burst.Time.Value = 0.5f, value => ParticleFixture.Number(value) == 0.5f);
        AssertEdit(rig, "cycles", () => burst.Cycles.Value = 3, value => ParticleFixture.Number(value) == 3);
        AssertEdit(rig, "interval", () => burst.Interval.Value = 0.2f, value => ParticleFixture.Number(value) == 0.2f);
        AssertEdit(rig, "probability", () => burst.Probability.Value = 0.25f, value => ParticleFixture.Number(value) == 0.25f);

        var before = rig.Json("bursts");
        AssertEdit(rig, "count", () => burst.Count.Mode = "TwoConstants", value => value["minMaxState"]!.GetValue<string>() == "TwoConstants");
        AssertEdit(rig, "count", () => burst.Count.Row<FloatFieldViewModel>("minScalar").Value = 5f, value => ParticleFixture.Number(value["minScalar"]) == 5);
        AssertEdit(rig, "count", () => burst.Count.Row<FloatFieldViewModel>("scalar").Value = 10f, value => ParticleFixture.Number(value["scalar"]) == 10);
        rig.Undo.Undo();
        rig.Undo.Undo();
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json("bursts"));
        for (var count = 0; count < 4; count++)
        {
            rig.Undo.Undo();
        }
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void Infinite_IsZeroCycles_AndTurningItOffRestoresOne()
    {
        using var rig = Make();
        var burst = Bursts(rig).Bursts[1];
        Assert.False(burst.IsInfinite);
        Assert.True(burst.IsCyclesEnabled);

        burst.IsInfinite = true;
        Assert.Equal(0, Cycles(rig));
        Assert.False(burst.IsCyclesEnabled);

        burst.IsInfinite = false;
        Assert.Equal(1, Cycles(rig));
        Assert.True(burst.IsCyclesEnabled);
    }

    [Fact]
    public void InsideAPrefabInstance_BurstsAreReadOnly()
    {
        var particles = Make().Data;
        using var context = PrefabTestContext.WithInstance("Box", null, particles.Clone());
        var list = ParticleFixture.EditorOf(context.InspectorFor("Box")).Row<BurstListViewModel>("bursts");
        var before = context.Entity("Box").FindComponent(ParticleFixture.TypeName)!.Get("bursts")!.ToJsonString();
        var canUndo = context.Undo.CanUndo;
        var burst = Assert.IsType<BurstRowViewModel>(list.Bursts[1]);

        Assert.True(list.IsLocked);
        Assert.Equal("Prefab のインスタンスでは、Bursts を変えられない。元の Prefab を開いて変える", list.LockedMessage);
        Assert.False(list.AddCommand.CanExecute(null));
        Assert.False(burst.RemoveCommand.CanExecute(null));
        Assert.All(
            [burst.Time.IsEnabled, burst.Count.IsEnabled, burst.Count.Row<FloatFieldViewModel>("scalar").IsEnabled, burst.IsCyclesEnabled,
             burst.Interval.IsEnabled, burst.Probability.IsEnabled], Assert.False);

        list.AddCommand.Execute(null);
        burst.RemoveCommand.Execute(null);
        burst.Time.Value = 7f;
        burst.Count.Row<FloatFieldViewModel>("scalar").Value = 7f;
        burst.Count.Mode = "TwoConstants";
        burst.IsInfinite = true;

        Assert.Equal(before, context.Entity("Box").FindComponent(ParticleFixture.TypeName)!.Get("bursts")!.ToJsonString());
        Assert.Equal(canUndo, context.Undo.CanUndo);
    }

    [Fact]
    public void AComponentAddedToAnInstance_AndANormalEntity_AreEditable()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        context.Undo.Execute(new AddComponentCommand(context.Scene, context.Entity("Box").Id, PrefabTestContext.Schema, ParticleFixture.TypeName));
        AssertEditable(ParticleFixture.EditorOf(context.InspectorFor("Box")));
        using var rig = Make();
        AssertEditable(rig.Editor);
    }

    private static void AssertEditable(ParticleSystemEditor editor)
    {
        var list = editor.Row<BurstListViewModel>("bursts");
        Assert.False(list.IsLocked);
        Assert.Equal(string.Empty, list.LockedMessage);
        var count = list.Bursts.Count;
        list.AddCommand.Execute(null);
        Assert.Equal(count + 1, list.Bursts.Count);
        list.Bursts[count].Time.Value = 7f;
        Assert.Equal(7f, list.Bursts[count].Time.Value);
        list.Bursts[count].RemoveCommand.Execute(null);
        Assert.Equal(count, list.Bursts.Count);
    }

    // 2 行目の、その項目だけが変わる。
    private static void AssertEdit(ParticleFixture rig, string name, Action edit, Func<JsonNode, bool> isExpected)
    {
        var before = rig.Data.Get("bursts")!.DeepClone().AsArray();
        edit();
        var after = rig.Data.Get("bursts")!.AsArray();
        Assert.True(isExpected(after[1]![name]!), $"{name}: {after[1]![name]!.ToJsonString()}");
        before[1]![name] = after[1]![name]!.DeepClone();
        Assert.Equal(before.ToJsonString(), after.ToJsonString());
    }

    private static int Cycles(ParticleFixture rig) => (int)ParticleFixture.Number(rig.Data.Get("bursts")![1]!["cycles"]);

    private static IEnumerable<float> Times(ParticleFixture rig)
    {
        return rig.Data.Get("bursts")!.AsArray().Select(burst => ParticleFixture.Number(burst!["time"]));
    }
}
