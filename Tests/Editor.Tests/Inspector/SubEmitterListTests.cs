using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Sub Emitters の行を、足す、消す、変える。行の中の、エンティティの参照の欄。</summary>
public sealed class SubEmitterListTests
{
    private const string Field = "subEmitters";

    // Emit Probability が 0.1、0.2、0.3 の 3 行。
    private static ParticleFixture Make()
    {
        return new ParticleFixture(data =>
        {
            var element = ParticleFixture.Schema.FindComponent(ParticleFixture.TypeName)!.FindField(Field)!.Element!.DefaultValue!;
            var rows = new JsonArray();
            foreach (var probability in new[] { 0.1, 0.2, 0.3 })
            {
                var item = element.DeepClone();
                item["emitProbability"] = probability;
                rows.Add(item);
            }
            data.Set(Field, rows);
        });
    }

    private static SubEmitterListViewModel List(ParticleFixture rig) => rig.Editor.Row<SubEmitterListViewModel>(Field);

    private static EntityId AddSystem(ParticleFixture rig, string name)
    {
        var id = rig.Scene.CreateEntity(name).Id;
        rig.Scene.AddComponent(id, ComponentData.CreateDefault(ParticleFixture.Schema, ParticleFixture.TypeName));
        return id;
    }

    [Fact]
    public void AddedRow_HasTheDefaults_AndOneUndoRemovesIt()
    {
        using var rig = Make();
        var list = List(rig);

        list.AddCommand.Execute(null);

        Assert.Equal(4, list.SubEmitters.Count);
        var added = list.SubEmitters[3];
        Assert.Null(added.System.Target);
        Assert.Equal("Birth", added.Type.Value);
        Assert.All(new[] { added.InheritColor, added.InheritSize, added.InheritRotation, added.InheritLifetime }, row => Assert.False(row.Value));
        Assert.Equal(1f, added.EmitProbability.Value);
        rig.Undo.Undo();
        Assert.Equal(3, list.SubEmitters.Count);
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void RemovingTheSecondRow_KeepsTheOthers_AndOneUndoRestoresIt()
    {
        using var rig = Make();
        var list = List(rig);
        var before = rig.Json(Field);

        list.SubEmitters[1].RemoveCommand.Execute(null);

        Assert.Equal([0.1f, 0.3f], list.SubEmitters.Select(row => row.EmitProbability.Value));
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json(Field));
        Assert.Equal([0.1f, 0.2f, 0.3f], list.SubEmitters.Select(row => row.EmitProbability.Value));
        Assert.False(rig.Undo.CanUndo);
    }

    [Fact]
    public void EachEdit_ChangesOnlyItsOwnValue_InOneUndo()
    {
        using var rig = Make();
        var row = List(rig).SubEmitters[1];
        AssertEdit(rig, "type", "\"Death\"", () => row.Type.Value = "Death");
        AssertEdit(rig, "inheritColor", "true", () => row.InheritColor.Value = true);
        AssertEdit(rig, "inheritSize", "true", () => row.InheritSize.Value = true);
        AssertEdit(rig, "inheritRotation", "true", () => row.InheritRotation.Value = true);
        AssertEdit(rig, "inheritLifetime", "true", () => row.InheritLifetime.Value = true);
        AssertEdit(rig, "emitProbability", "0.5", () => row.EmitProbability.Value = 0.5f);
    }

    [Fact]
    public void TheReference_AcceptsOnlyAParticleSystem()
    {
        using var rig = Make();
        var child = AddSystem(rig, "Child");
        var plain = rig.Scene.CreateEntity("Plain").Id;
        var reference = List(rig).SubEmitters[0].System;
        var before = rig.Json(Field);

        Assert.False(reference.Drop([plain]));
        Assert.Equal(before, rig.Json(Field));
        Assert.False(rig.Undo.CanUndo);

        Assert.True(reference.Drop([child]));
        Assert.Equal(child.ToString(), rig.Data.Get(Field)![0]!["system"]!["entity"]!.GetValue<string>());
        Assert.Equal("Child", reference.DisplayText);
        var dropped = rig.Json(Field);
        rig.Undo.Undo();
        Assert.Equal(before, rig.Json(Field));
        Assert.False(rig.Undo.CanUndo);

        var picker = reference.CreatePicker();
        Assert.DoesNotContain("Plain", picker.Items.Select(item => item.Name));
        picker.Choose(picker.Items.Single(item => item.Name == "Child"));
        Assert.Equal(dropped, rig.Json(Field));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void ADisposedReference_DoesNotFollowTheScene(bool disposesInspector)
    {
        var rig = Make();
        var child = AddSystem(rig, "Child");
        var list = List(rig);
        var reference = list.SubEmitters[2].System;
        Assert.True(reference.Drop([child]));
        var notified = 0;
        reference.PropertyChanged += (_, _) => notified++;
        Rename("First");
        Assert.True(notified > 0);

        if (disposesInspector)
        {
            rig.Dispose();
        }
        else
        {
            list.SubEmitters[2].RemoveCommand.Execute(null);
        }
        notified = 0;
        Rename("Second");

        Assert.Equal(0, notified);
        rig.Dispose();

        void Rename(string name) => rig.Undo.Execute(SetFieldsCommand.Create(rig.Scene, child, EntityInfoView.TypeName, ("name", name)));
    }

    private static void AssertEdit(ParticleFixture rig, string name, string expected, Action edit)
    {
        var before = rig.Data.Get(Field)!.DeepClone();
        edit();
        var expectedRows = before.DeepClone();
        expectedRows[1]![name] = JsonNode.Parse(expected);
        Assert.Equal(expectedRows.ToJsonString(), rig.Json(Field));
        rig.Undo.Undo();
        Assert.Equal(before.ToJsonString(), rig.Json(Field));
        Assert.False(rig.Undo.CanUndo);
    }
}
