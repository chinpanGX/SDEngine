using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests;

// 受け入れ条件 1（FR-INS-01）。ヘッダの表示、複数選択、編集の Undo、Tag と Layer の一覧（25_Inspector 3.4 節）。
public class InspectorHeaderTests
{
    [Fact]
    public void One_selected_entity_shows_the_header_fields()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var light = scene.CreateEntity("Directional Light");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);

        selection.Set([light.Id], light.Id);

        Assert.False(inspector.IsMultiSelection);
        Assert.Equal(light.Id, inspector.TargetId);
        Assert.NotNull(inspector.Header);
        Assert.Equal("Directional Light", inspector.Header!.Name);
        Assert.True(inspector.Header.IsActive);
        Assert.False(inspector.Header.IsStatic);
        Assert.Equal("Untagged", inspector.Header.Tag);
        Assert.Equal("Default", inspector.Header.Layer.Name);
    }

    [Fact]
    public void Two_selected_entities_show_only_the_message()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var inspector = new InspectorViewModel(scene, selection, undo, schema);

        var a = scene.CreateEntity("A");
        selection.Set([a.Id, scene.CreateEntity("B").Id], a.Id);

        Assert.True(inspector.IsMultiSelection);
        Assert.Equal("2 個のオブジェクトを選択中。複数の同時編集には対応しない", inspector.MultiSelectionMessage);
        Assert.Null(inspector.Header);
        Assert.Null(inspector.TargetId);
        Assert.Empty(inspector.Components);
    }

    [Fact]
    public void Nothing_selected_shows_nothing()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        selection.Set([], null);

        Assert.False(inspector.IsMultiSelection);
        Assert.Null(inspector.MultiSelectionMessage);
        Assert.Null(inspector.Header);
        Assert.Null(inspector.TargetId);
        Assert.Empty(inspector.Components);
    }

    [Fact]
    public void One_selected_entity_lists_its_components_from_the_schema()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);

        selection.Set([entity.Id], entity.Id);

        // EntityInfo はヘッダが受け持つので、一覧には入れない。
        Assert.Equal(["Transform"], inspector.Components.Select(component => component.TypeName));
    }

    [Fact]
    public void Renaming_is_one_undo_step_after_commit()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.EditName("Floor");   // 入力中は確定しない
        Assert.Equal("Cube", scene.GetEntityInfo(entity).Name);
        Assert.Equal(0, undo.UndoCount);
        inspector.Header.CommitName();         // Enter かフォーカスが外れたとき

        Assert.Equal("Floor", scene.GetEntityInfo(entity).Name);
        Assert.Equal(1, undo.UndoCount);
        undo.Undo();
        Assert.Equal("Cube", scene.GetEntityInfo(entity).Name);
    }

    [Fact]
    public void Committing_twice_pushes_only_one_undo_step()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.EditName("Floor");
        inspector.Header.CommitName();   // Enter
        inspector.Header.CommitName();   // そのあとにフォーカスが外れた

        Assert.Equal(1, undo.UndoCount);
    }

    [Fact]
    public void Committing_the_unchanged_name_pushes_nothing()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.EditName("Cube");
        inspector.Header.CommitName();

        Assert.Equal(0, undo.UndoCount);
    }

    [Fact]
    public void Name_setter_commits_in_one_step()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.Name = "Wall";

        Assert.Equal("Wall", scene.GetEntityInfo(entity).Name);
        Assert.Equal(1, undo.UndoCount);
    }

    [Fact]
    public void Changing_the_selection_commits_the_name_being_typed()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var first = scene.CreateEntity("First");
        var second = scene.CreateEntity("Second");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([first.Id], first.Id);

        inspector.Header!.EditName("Renamed");
        selection.Set([second.Id], second.Id);

        Assert.Equal("Renamed", scene.GetEntityInfo(first).Name);
        Assert.Equal(1, undo.UndoCount);
        Assert.Equal("Second", inspector.Header!.Name);
    }

    [Fact]
    public void Active_can_be_changed_and_undone()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.IsActive = false;

        Assert.False(scene.GetEntityInfo(entity).IsActive);
        undo.Undo();
        Assert.True(scene.GetEntityInfo(entity).IsActive);
        Assert.True(inspector.Header.IsActive);
    }

    [Fact]
    public void Static_can_be_changed_and_undone()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.IsStatic = true;

        Assert.True(scene.GetEntityInfo(entity).IsStatic);
        undo.Undo();
        Assert.False(scene.GetEntityInfo(entity).IsStatic);
    }

    [Fact]
    public void Tag_can_be_changed_and_undone()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.Tag = "Player";

        Assert.Equal("Player", scene.GetEntityInfo(entity).Tag);
        undo.Undo();
        Assert.Equal("Untagged", scene.GetEntityInfo(entity).Tag);
        Assert.Equal("Untagged", inspector.Header.Tag);
    }

    [Fact]
    public void Layer_can_be_changed_and_undone()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        inspector.Header!.Layer = inspector.Header.LayerChoices.Single(layer => layer.Name == "Water");

        Assert.Equal(4, scene.GetEntityInfo(entity).Layer);
        Assert.Equal("Water", inspector.Header.Layer.Name);
        undo.Undo();
        Assert.Equal(0, scene.GetEntityInfo(entity).Layer);
        Assert.Equal("Default", inspector.Header.Layer.Name);
    }

    [Fact]
    public void A_layer_without_a_name_is_shown_with_its_number()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        scene.GetEntityInfo(entity).Layer = 3;
        var inspector = new InspectorViewModel(scene, selection, undo, schema);

        selection.Set([entity.Id], entity.Id);

        Assert.Equal(3, inspector.Header!.Layer.Index);
        Assert.Equal("Layer 3", inspector.Header.Layer.Name);
    }

    [Fact]
    public void Header_follows_changes_made_to_the_scene_elsewhere()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);
        var changed = new List<string?>();
        inspector.Header!.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        scene.SetFields(entity.Id, EntityInfoView.TypeName, [("name", System.Text.Json.Nodes.JsonValue.Create("Moved"))]);

        Assert.Equal("Moved", inspector.Header.Name);
        Assert.Contains(nameof(EntityHeaderViewModel.Name), changed);
    }

    [Fact]
    public void Destroying_the_selected_entity_clears_the_inspector()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        scene.DestroyEntity(entity.Id);

        Assert.Null(inspector.Header);
        Assert.Null(inspector.TargetId);
    }

    [Fact]
    public void Tag_and_layer_lists_are_the_unity_defaults()
    {
        Assert.Equal(["Untagged", "Respawn", "Finish", "EditorOnly", "MainCamera", "Player", "GameController"],
                     TagLayerDefaults.Tags);
        Assert.Equal([(0, "Default"), (1, "TransparentFX"), (2, "Ignore Raycast"), (4, "Water"), (5, "UI")],
                     TagLayerDefaults.NamedLayers.Select(layer => (layer.Index, layer.Name)));
    }

    [Fact]
    public void Layer_choices_are_only_the_five_named_layers()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        var inspector = new InspectorViewModel(scene, selection, undo, schema);
        selection.Set([entity.Id], entity.Id);

        Assert.Equal(["Default", "TransparentFX", "Ignore Raycast", "Water", "UI"],
                     inspector.Header!.LayerChoices.Select(layer => layer.Name));
    }
}