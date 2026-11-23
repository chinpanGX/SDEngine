using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Fields;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-INS-07（FR-INS-03 から引き継いだ、エンティティ参照の欄）。Hierarchy の行のドロップと選択リストで割り当てる。
public sealed class EntityReferenceFieldViewModelTests : IDisposable
{
    // requiredComponents は、型情報の見本（25_Inspector 3.4 節）の形
    private const string Fields = """
        [{"name":"target","ftype":"ref","ref":{"kind":"entity","requiredComponents":["FixtureComponent"]},"default":null,"meta":{}}]
        """;

    private readonly ReferenceRig _rig = new(Fields);

    public void Dispose() => _rig.Dispose();

    private EntityReferenceFieldViewModel Field => _rig.Component.Field<EntityReferenceFieldViewModel>("target");

    [Fact]
    public void Dropping_an_entity_with_the_required_components_stores_its_guid_and_undo_restores()
    {
        Assert.Equal("None (Entity)", Field.DisplayText);
        Assert.Equal(["FixtureComponent"], Field.RequiredComponents);

        Assert.True(Field.CanAccept(_rig.Other.Id));
        Assert.True(Field.Drop([_rig.Other.Id]));

        Assert.Equal(_rig.Other.Id.ToString(), _rig.Data.Get("target")!["entity"]!.GetValue<string>());
        Assert.Equal("Other", Field.DisplayText);
        Assert.Equal(_rig.Other.Id, Field.Target);
        Assert.Equal(1, _rig.Undo.UndoCount);

        _rig.Undo.Undo();
        Assert.Null(_rig.Data.Get("target"));
        Assert.Equal("None (Entity)", Field.DisplayText);
        Assert.Null(Field.Target);
    }

    [Fact]
    public void An_entity_without_the_required_component_more_than_one_entity_and_an_unknown_one_are_not_accepted()
    {
        Assert.False(Field.CanAccept(_rig.Bare.Id));
        Assert.False(Field.Drop([_rig.Bare.Id]));
        Assert.False(Field.Drop([_rig.Owner.Id, _rig.Other.Id]));
        Assert.False(Field.Drop([]));
        Assert.False(Field.Drop([EntityId.NewId()]));
        Assert.Null(_rig.Data.Get("target"));
        Assert.Equal(0, _rig.Undo.UndoCount);
    }

    [Fact]
    public void A_destroyed_target_is_shown_as_none_while_the_value_is_kept()
    {
        Field.Drop([_rig.Other.Id]);
        _rig.Scene.DestroyEntity(_rig.Other.Id);

        Assert.Equal("None (Entity)", Field.DisplayText);
        Assert.False(Field.HasTarget);
        Assert.NotNull(_rig.Data.Get("target"));
    }

    [Fact]
    public void The_name_follows_a_rename_in_the_scene()
    {
        Field.Drop([_rig.Other.Id]);
        var changed = 0;
        Field.PropertyChanged += (_, e) => changed += e.PropertyName == nameof(EntityReferenceFieldViewModel.DisplayText) ? 1 : 0;

        _rig.Scene.SetFields(_rig.Other.Id, EntityInfoView.TypeName, [("name", JsonValue.Create("Renamed"))]);

        Assert.Equal("Renamed", Field.DisplayText);
        Assert.True(changed > 0);
    }

    [Fact]
    public void The_picker_lists_only_entities_that_have_the_required_components()
    {
        var picker = Field.CreatePicker();
        Assert.Equal(["None", "Owner", "Other"], picker.Items.Select(item => item.Name));

        picker.SearchText = "oth";
        Assert.Equal(["None", "Other"], picker.Items.Select(item => item.Name));

        picker.Choose(picker.Items.Single(item => item.Name == "Other"));
        Assert.Equal(_rig.Other.Id, Field.Target);
        picker.SearchText = "";
        picker.Choose(picker.Items[0]);
        Assert.Null(Field.Target);
        Assert.Equal(2, _rig.Undo.UndoCount);
    }

    [Fact]
    public void Disposing_the_inspector_stops_the_field_from_listening_to_the_scene()
    {
        Field.Drop([_rig.Other.Id]);
        var changed = 0;
        Field.PropertyChanged += (_, _) => changed++;
        _rig.Component.Dispose();
        changed = 0;

        _rig.Scene.SetFields(_rig.Other.Id, EntityInfoView.TypeName, [("name", JsonValue.Create("After"))]);

        Assert.Equal(0, changed);
    }
}
