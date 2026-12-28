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

    [Fact]   // 4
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
    public void Particle_components_are_listed()
    {
        var vm = AddComponentFixture.Open(SampleScenes.LoadSchema(), entityWith: []);
        Assert.Equal(["Particle System", "Particle System Renderer"],
                     vm.Categories.Single(category => category.Name == "Effects").Items.Select(item => item.DisplayName));
    }

    [Fact]
    public void The_renderer_comes_with_the_particle_system()
    {
        var (scene, entity, undo, vm) = AddComponentFixture.OpenWithScene(SampleScenes.LoadSchema());
        vm.AddCommand.Execute(vm.AllItems.Single(item => item.TypeName == "ParticleSystem"));
        Assert.True(scene.HasComponent(entity, "ParticleSystem"));
        Assert.True(scene.HasComponent(entity, "ParticleSystemRenderer"));
        Assert.Equal(0.5, scene.GetField<double>(entity, "ParticleSystemRenderer", "maxParticleSize"));   // 型情報の既定値
        undo.Undo();   // 1 回で両方が消える
        Assert.False(scene.HasComponent(entity, "ParticleSystem"));
        Assert.False(scene.HasComponent(entity, "ParticleSystemRenderer"));
        undo.Redo();
        Assert.True(scene.HasComponent(entity, "ParticleSystem"));
        Assert.True(scene.HasComponent(entity, "ParticleSystemRenderer"));
    }

    [Fact]
    public void A_renderer_that_was_already_there_is_kept()
    {
        var (scene, entity, undo, vm) = AddComponentFixture.OpenWithScene(SampleScenes.LoadSchema(), ["ParticleSystemRenderer"]);
        var renderer = scene.Find(entity.Id)!.FindComponent("ParticleSystemRenderer")!;
        renderer.Set("maxParticleSize", 0.75);
        vm.AddCommand.Execute(vm.AllItems.Single(item => item.TypeName == "ParticleSystem"));
        Assert.True(scene.HasComponent(entity, "ParticleSystem"));
        Assert.Same(renderer, scene.Find(entity.Id)!.FindComponent("ParticleSystemRenderer"));
        undo.Undo();
        Assert.False(scene.HasComponent(entity, "ParticleSystem"));
        Assert.Same(renderer, scene.Find(entity.Id)!.FindComponent("ParticleSystemRenderer"));
        Assert.Equal(0.75, renderer.Get("maxParticleSize")!.GetValue<double>());
        undo.Redo();
        Assert.True(scene.HasComponent(entity, "ParticleSystem"));
        Assert.Same(renderer, scene.Find(entity.Id)!.FindComponent("ParticleSystemRenderer"));
    }

    [Fact]
    public void The_renderer_alone_does_not_bring_the_particle_system()
    {
        var (scene, entity, _, vm) = AddComponentFixture.OpenWithScene(SampleScenes.LoadSchema());
        vm.AddCommand.Execute(vm.AllItems.Single(item => item.TypeName == "ParticleSystemRenderer"));
        Assert.True(scene.HasComponent(entity, "ParticleSystemRenderer"));
        Assert.False(scene.HasComponent(entity, "ParticleSystem"));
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

    [Fact]   // C++ が出した型情報（schema.json）の Clip Key Input が、Animation に出て追加できる
    public void Clip_Key_Input_is_listed_under_Animation_and_can_be_added()
    {
        var (scene, entity, _, vm) = AddComponentFixture.OpenWithScene(SampleScenes.LoadSchema());
        var item = vm.Categories.Single(category => category.Name == "Animation").Items
            .Single(candidate => candidate.TypeName == "ClipKeyInput");
        Assert.Equal("Clip Key Input", item.DisplayName);
        vm.AddCommand.Execute(item);
        Assert.True(scene.HasComponent(entity, "ClipKeyInput"));
    }

    [Fact]   // C++ が出した型情報（schema.json）の Orbit Camera が、Camera に出て追加できる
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
