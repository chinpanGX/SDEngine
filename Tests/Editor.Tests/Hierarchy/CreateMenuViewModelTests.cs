using System.Text.Json.Nodes;
using Xunit;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;

namespace SDEngine.Editor.Tests;

/// <summary>Hierarchy の作成メニュー（項目、名前、親、位置、Undo）。</summary>
public sealed class CreateMenuViewModelTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private static (CreateMenuViewModel Menu, SceneDocument Document, UndoStack Stack, SelectionService Selection) Make(string tree = "Root(A)")
    {
        var (document, _) = TestScenes.Tree(tree);
        var stack = new UndoStack();
        var selection = new SelectionService();
        return (new CreateMenuViewModel(document, selection, stack, Schema), document, stack, selection);
    }

    private static IEnumerable<MenuItemViewModel> Leaves(IEnumerable<MenuItemViewModel> items)
    {
        return items.SelectMany(item => item.Children.Count == 0 ? [item] : Leaves(item.Children));
    }

    [Fact]
    public void MenuHasTheGroupsAndItemsOfUnity()  // 項目
    {
        var (menu, _, _, _) = Make();
        Assert.Equal(["Create Empty", "3D Object", "Light", "Camera", "Volume", "UI"], menu.Items.Select(item => item.Header));
        Assert.Equal(["Cube", "Sphere", "Plane"], menu.Items[1].Children.Select(item => item.Header));
        Assert.Equal(["Directional Light", "Point Light", "Spot Light"], menu.Items[2].Children.Select(item => item.Header));
        Assert.Equal(["Global Volume", "Box Volume", "Sphere Volume"], menu.Items[4].Children.Select(item => item.Header));
        Assert.Equal(["Canvas", "Image", "Text", "Button", "Toggle", "Slider"], menu.Items[5].Children.Select(item => item.Header));
    }

    [Fact]
    public void EveryLeafCreatesAnEntityNamedAfterTheItemAtTheOrigin()  // 名前、原点
    {
        var (menu, document, _, selection) = Make();
        // Canvas も一緒に作る項目は、EntityCreatorTests で見る。
        var withCanvas = EntityTemplates.All.Where(template => template.NeedsCanvas).Select(template => template.Name).ToList();
        foreach (var leaf in Leaves(menu.Items).Where(leaf => !withCanvas.Contains(leaf.Header)))
        {
            var before = document.EntityCount;
            Assert.True(leaf.Command!.CanExecute(null));
            leaf.Command.Execute(null);
            Assert.Equal(before + 1, document.EntityCount);
            var created = document.Roots[^1];
            var expectedName = leaf.Header == "Create Empty" ? "GameObject" : leaf.Header;
            Assert.Equal(expectedName, document.EntityInfo(created).Name);
            var transform = new TransformView(document.Find(created)!.Components.Single(c => c.TypeName == "Transform"));
            Assert.Equal(System.Numerics.Vector3.Zero, transform.LocalPosition);
            Assert.Equal(created, selection.Primary);
        }
    }

    [Fact]
    public void RightClickedEntityBecomesTheParentAndNullMeansTopLevel()  // 親
    {
        var (menu, document, _, _) = Make();
        var parent = document.Roots[0];
        var cube = menu.Items[1].Children[0].Command!;
        cube.Execute(parent);
        var child = document.Children(parent).Last();
        Assert.Equal("Cube", document.EntityInfo(child).Name);
        Assert.Equal(parent, document.Find(child)!.Parent);
        cube.Execute(null);
        Assert.Equal(1, document.Roots.Count(id => document.EntityInfo(id).Name == "Cube"));
    }

    [Fact]
    public void PrimitivesUseTransformMeshFilterAndMeshRendererWithTheBuiltinAssets()  // 3D Object
    {
        var (menu, document, _, _) = Make();
        var expected = new[] { ("Cube", BuiltinAssets.Cube), ("Sphere", BuiltinAssets.Sphere), ("Plane", BuiltinAssets.Plane) };
        foreach (var (name, mesh) in expected)
        {
            var id = menu.Create(EntityTemplates.Get(name), null);
            var data = document.Find(id)!.Components;
            Assert.Equal(["EntityInfo", "Transform", "MeshFilter", "MeshRenderer"], data.Select(c => c.TypeName));
            Assert.Equal(mesh.ToJson().ToJsonString(), data.Single(c => c.TypeName == "MeshFilter").Get("mesh")!.ToJsonString());
            var materials = (JsonArray)data.Single(c => c.TypeName == "MeshRenderer").Get("materials")!;
            Assert.Equal(BuiltinAssets.DefaultMaterial.ToJson().ToJsonString(), materials.Single()!.ToJsonString());
        }
    }

    [Fact]
    public void LightsAndVolumesSetOnlyTheirKind()  // Light、Volume
    {
        var (menu, document, _, _) = Make();
        string Field(EntityId id, string type, string field) => document.Find(id)!.Components.Single(c => c.TypeName == type).Get(field)!.GetValue<string>();
        Assert.Equal("Directional", Field(menu.Create(EntityTemplates.Get("DirectionalLight"), null), "Light", "type"));
        Assert.Equal("Point", Field(menu.Create(EntityTemplates.Get("PointLight"), null), "Light", "type"));
        Assert.Equal("Spot", Field(menu.Create(EntityTemplates.Get("SpotLight"), null), "Light", "type"));
        var global = menu.Create(EntityTemplates.Get("GlobalVolume"), null);
        Assert.Equal("Global", Field(global, "Volume", "mode"));
        var box = menu.Create(EntityTemplates.Get("BoxVolume"), null);
        Assert.Equal(("Local", "Box"), (Field(box, "Volume", "mode"), Field(box, "Volume", "shape")));
        var sphere = menu.Create(EntityTemplates.Get("SphereVolume"), null);
        Assert.Equal(("Local", "Sphere"), (Field(sphere, "Volume", "mode"), Field(sphere, "Volume", "shape")));
        Assert.Contains(document.Find(menu.Create(EntityTemplates.Get("Camera"), null))!.Components, c => c.TypeName == "Camera");
    }

    [Fact]
    public void TheGameObjectMenuShowsTheSameItems()  // メニューバー
    {
        var (menu, document, _, _) = Make();
        var main = MainMenuViewModel.Create(new FakeShellCommands(), FakeShellCommands.SamplePanels, menu.Items);
        var gameObject = main.Items.Single(item => item.Header == "GameObject");
        Assert.Same(menu.Items, gameObject.Children);
        gameObject.Children[3].Command!.Execute(null);
        Assert.Equal("Camera", document.EntityInfo(document.Roots[^1]).Name);
    }

    [Fact]
    public void ACreateIsOneUndoAndSelectsTheNewEntity()  // Undo 1 回
    {
        var (menu, _, stack, selection) = Make();
        var id = menu.Create(EntityTemplates.Get("Cube"), null);
        Assert.Equal(1, stack.UndoCount);
        Assert.Equal([id], selection.Selected);
        Assert.Equal("Create Cube", stack.NextUndoName);
    }
}
