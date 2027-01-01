using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Particles;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>Particle System の Collision の Planes: エンティティ参照の並びの編集。</summary>
public sealed class EntityListTests
{
    private const string Planes = "collisionPlanes";

    [Fact]
    public void AddAssignAndRemove_AreOneUndoEach()
    {
        using var rig = new ParticleFixture();
        var floor = rig.Scene.CreateEntity("Floor").Id;
        var list = rig.Editor.Row<EntityListViewModel>(Planes);
        Assert.Empty(list.Elements);
        Assert.False(list.RemoveCommand.CanExecute(null));

        list.AddCommand.Execute(null);
        list.AddCommand.Execute(null);
        Assert.Equal("[null,null]", rig.Json(Planes));
        Assert.Equal(["Element 0", "Element 1"], list.Elements.Select(element => element.Label));
        Assert.Equal("Inspector.ParticleSystem.collisionPlanes.Element1", list.Elements[1].AutomationId);

        Assert.True(list.Elements[1].Drop([floor]));
        Assert.Equal($$"""[null,{"entity":"{{floor}}"}]""", rig.Json(Planes));
        Assert.Equal(["None (Entity)", "Floor"], list.Elements.Select(element => element.DisplayText));

        rig.Undo.Undo();
        Assert.Equal("[null,null]", rig.Json(Planes));
        rig.Undo.Redo();
        list.RemoveCommand.Execute(null);
        Assert.Equal("[null]", rig.Json(Planes));
        Assert.Single(list.Elements);
        rig.Undo.Undo();
        Assert.Equal("Floor", list.Elements[1].DisplayText);
    }

    [Fact]
    public void Planes_AndCollidesWith_FollowTheType()
    {
        using var rig = new ParticleFixture();
        var planes = rig.Editor.Sections.SelectMany(section => section.Rows).Single(row => row.Name == Planes);
        var layers = rig.Editor.Sections.SelectMany(section => section.Rows).Single(row => row.Name == "collisionCollidesWith");
        Assert.True(planes.IsVisible);
        Assert.False(layers.IsVisible);

        rig.Editor.Row<SDEngine.Editor.Core.Inspector.Fields.EnumFieldViewModel>("collisionType").Value = "World";

        Assert.False(planes.IsVisible);
        Assert.True(layers.IsVisible);
    }

    [Fact]
    public void APrefabInstance_CannotBeEdited()
    {
        var particles = ComponentData.CreateDefault(PrefabTestContext.Schema, ParticleFixture.TypeName);
        particles.Set(Planes, new System.Text.Json.Nodes.JsonArray((System.Text.Json.Nodes.JsonNode?)null));
        using var context = PrefabTestContext.WithInstance("Box", null, particles);
        var list = ParticleFixture.EditorOf(context.InspectorFor("Box")).Row<EntityListViewModel>(Planes);
        var box = context.Entity("Box");

        Assert.True(list.IsLocked);
        Assert.NotEmpty(list.LockedMessage);
        Assert.False(list.AddCommand.CanExecute(null));
        Assert.False(list.RemoveCommand.CanExecute(null));
        Assert.False(list.Elements.Single().Drop([box.Id]));
        list.Elements.Single().Assign(box.Id);
        Assert.Equal("[null]", box.FindComponent(ParticleFixture.TypeName)!.Get(Planes)!.ToJsonString());
    }
}
