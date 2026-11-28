using Xunit;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

public class AddComponentTests
{
    // テスト用の型情報: Rendering に Camera / Light / Mesh Renderer、Misc に Dummy（カテゴリ名はテストの中だけのもの）
    private static readonly SchemaDocument Schema = SchemaFixtures.Components("""
        [{"type":"Camera","category":"Rendering","fields":[{"default":60.0,"ftype":"float","meta":{},"name":"fieldOfView"}]},
         {"type":"Light","category":"Rendering","fields":[]},
         {"type":"MeshRenderer","category":"Rendering","fields":[]},
         {"type":"Dummy","category":"Misc","fields":[]}]
        """);

    [Fact]   // 1
    public void Components_are_grouped_by_their_category()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: []);
        Assert.Equal(["Misc", "Rendering"], vm.Categories.Select(category => category.Name));   // 名前の順
        Assert.Equal(["Camera", "Light", "Mesh Renderer"],
                     vm.Categories.Single(category => category.Name == "Rendering").Items.Select(item => item.DisplayName));
    }

    [Fact]   // 2
    public void Search_text_narrows_the_items_across_categories()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: []);
        vm.SearchText = "REN";   // 大文字と小文字を区別しない
        Assert.Equal(["Mesh Renderer"], vm.VisibleItems.Select(item => item.DisplayName));
        vm.SearchText = "m";     // カテゴリをまたいで 1 つの一覧
        Assert.Equal(["Camera", "Dummy", "Mesh Renderer"], vm.VisibleItems.Select(item => item.DisplayName).Order());
    }

    [Fact]   // 3
    public void Already_added_component_is_disabled()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: ["Light"]);
        var light = vm.AllItems.Single(item => item.TypeName == "Light");
        Assert.True(light.IsAdded);
        Assert.False(light.IsEnabled);
        Assert.False(vm.AddCommand.CanExecute(light));
        Assert.True(vm.AllItems.Where(item => item != light).All(item => item.IsEnabled));
    }

    [Fact]   // 4（受け入れ条件 1）
    public void Adding_a_component_can_be_undone_and_redone()
    {
        var (scene, entity, undo, vm) = AddComponentFixture.OpenWithScene(Schema);
        vm.AddCommand.Execute(vm.AllItems.Single(item => item.TypeName == "Camera"));
        Assert.True(scene.HasComponent(entity, "Camera"));
        Assert.Equal(60.0, scene.GetField<double>(entity, "Camera", "fieldOfView"));   // 型情報の既定値
        undo.Undo();
        Assert.False(scene.HasComponent(entity, "Camera"));
        undo.Redo();
        Assert.True(scene.HasComponent(entity, "Camera"));
        Assert.Equal(60.0, scene.GetField<double>(entity, "Camera", "fieldOfView"));
    }

    [Fact]
    public void The_added_flag_follows_the_scene_through_undo_and_redo()
    {
        var (_, _, undo, vm) = AddComponentFixture.OpenWithScene(Schema);
        var camera = vm.AllItems.Single(item => item.TypeName == "Camera");
        vm.AddCommand.Execute(camera);
        Assert.True(camera.IsAdded);
        Assert.False(camera.IsEnabled);
        undo.Undo();
        Assert.False(camera.IsAdded);
        Assert.True(vm.AddCommand.CanExecute(camera));
        undo.Redo();
        Assert.True(camera.IsAdded);
    }

    [Fact]
    public void Adding_an_added_component_does_nothing()
    {
        var (_, _, undo, vm) = AddComponentFixture.OpenWithScene(Schema, ["Light"]);
        vm.AddCommand.Execute(vm.AllItems.Single(item => item.TypeName == "Light"));
        Assert.Equal(0, undo.UndoCount);
    }

    [Fact]
    public void An_open_category_shows_its_items_and_an_empty_search_shows_none_across_categories()
    {
        var vm = AddComponentFixture.Open(Schema, entityWith: []);
        Assert.Empty(vm.VisibleItems);
        vm.OpenCategory = "Misc";
        Assert.Equal(["Dummy"], vm.VisibleItems.Select(item => item.DisplayName));
        vm.SearchText = "camera";   // 検索中はカテゴリをまたぐ
        Assert.Equal(["Camera"], vm.VisibleItems.Select(item => item.DisplayName));
        vm.SearchText = "";
        Assert.Equal(["Dummy"], vm.VisibleItems.Select(item => item.DisplayName));
    }

    [Fact]
    public void The_entity_header_is_not_listed()
    {
        var vm = AddComponentFixture.Open(SampleScenes.LoadSchema(), entityWith: []);
        Assert.DoesNotContain(vm.AllItems, item => item.TypeName == EntityInfoView.TypeName);
    }

    [Fact]
    public void The_inspector_makes_a_fresh_popup_only_for_a_single_selection()
    {
        var (scene, selection, undo, schema) = InspectorFixture.Create();
        var entity = scene.CreateEntity("Cube");
        using var inspector = new InspectorViewModel(scene, selection, undo, schema);
        Assert.False(inspector.CanAddComponent);
        Assert.Null(inspector.CreateAddComponent());

        selection.Set([entity.Id], entity.Id);
        Assert.True(inspector.CanAddComponent);
        using var first = inspector.CreateAddComponent()!;
        first.SearchText = "x";
        using var second = inspector.CreateAddComponent()!;
        Assert.Equal(string.Empty, second.SearchText);   // 開くたびに空から始まる

        var other = scene.CreateEntity("Sphere");
        selection.Set([entity.Id, other.Id], entity.Id);
        Assert.False(inspector.CanAddComponent);
        Assert.Null(inspector.CreateAddComponent());
    }

    [Fact]   // FR-PLAY-02: C++ が出した型情報（schema.json）の Clip Key Input が、Animation に出て追加できる
    public void Clip_Key_Input_is_listed_under_Animation_and_can_be_added()
    {
        var (scene, entity, _, vm) = AddComponentFixture.OpenWithScene(SampleScenes.LoadSchema());
        var item = vm.Categories.Single(category => category.Name == "Animation").Items
            .Single(candidate => candidate.TypeName == "ClipKeyInput");
        Assert.Equal("Clip Key Input", item.DisplayName);
        vm.AddCommand.Execute(item);
        Assert.True(scene.HasComponent(entity, "ClipKeyInput"));
    }

    [Fact]   // FR-PLAY-03: C++ が出した型情報（schema.json）の Orbit Camera が、Camera に出て追加できる
    public void Orbit_Camera_is_listed_under_Camera_and_can_be_added()
    {
        var (scene, entity, _, vm) = AddComponentFixture.OpenWithScene(SampleScenes.LoadSchema());
        var item = vm.Categories.Single(category => category.Name == "Camera").Items
            .Single(candidate => candidate.TypeName == "OrbitCamera");
        Assert.Equal("Orbit Camera", item.DisplayName);
        vm.AddCommand.Execute(item);
        Assert.True(scene.HasComponent(entity, "OrbitCamera"));
    }
}
