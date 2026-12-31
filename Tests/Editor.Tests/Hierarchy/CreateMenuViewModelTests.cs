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
        Assert.Equal(["Create Empty", "3D Object", "Light", "Camera", "Volume", "UI", "Audio", "Visual Effects"], menu.Items.Select(item => item.Header));
        Assert.Equal(["Cube", "Sphere", "Plane"], menu.Items[1].Children.Select(item => item.Header));
        Assert.Equal(["Directional Light", "Point Light", "Spot Light"], menu.Items[2].Children.Select(item => item.Header));
        Assert.Equal(["Global Volume", "Box Volume", "Sphere Volume"], menu.Items[4].Children.Select(item => item.Header));
        Assert.Equal(["Canvas", "Image", "Text", "Button", "Toggle", "Slider", "Scrollbar", "Scroll View", "Input Field"], menu.Items[5].Children.Select(item => item.Header));
        Assert.Equal(["Particle System"], menu.Items[7].Children.Select(item => item.Header));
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
    public void PlaneHasAMeshColliderWithTheBuiltinPlane()
    {
        var (menu, document, stack, _) = Make();
        var id = menu.Create(EntityTemplates.Get("Plane"), null);

        void AssertCollider(SceneDocument scene)
        {
            var collider = scene.Find(id)!.FindComponent("MeshCollider")!;
            Assert.True(JsonNode.DeepEquals(BuiltinAssets.Plane.ToJson(), collider.Get("mesh")));
            Assert.False(collider.Get("convex")!.GetValue<bool>());
            Assert.False(collider.Get("isTrigger")!.GetValue<bool>());
            Assert.True(collider.Get("enabled")!.GetValue<bool>());
        }

        AssertCollider(document);
        var yaml = SceneYaml.Write(document, Schema);
        var reloaded = new SceneDocument();
        reloaded.ReplaceAll(SceneYaml.Read(yaml, Schema));
        AssertCollider(reloaded);
        Assert.Equal(yaml, SceneYaml.Write(reloaded, Schema));

        stack.Undo();
        Assert.Null(document.Find(id));
        stack.Redo();
        AssertCollider(document);
    }

    [Fact]
    public void PrimitivesUseTransformMeshFilterAndMeshRendererWithTheBuiltinAssets()  // 3D Object
    {
        var (menu, document, _, _) = Make();
        var expected = new (string, AssetRef, string[])[]
        {
            ("Cube", BuiltinAssets.Cube, ["BoxCollider"]),
            ("Sphere", BuiltinAssets.Sphere, ["SphereCollider"]),
            ("Plane", BuiltinAssets.Plane, ["MeshCollider"]),
        };
        foreach (var (name, mesh, colliders) in expected)
        {
            var id = menu.Create(EntityTemplates.Get(name), null);
            var data = document.Find(id)!.Components;
            Assert.Equal(["EntityInfo", "Transform", "MeshFilter", "MeshRenderer", .. colliders], data.Select(c => c.TypeName));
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

    // メッシュの大きさは C# から引けない。ここの数字が内蔵のメッシュと合うことは、C++ のテストが確かめる。
    [Fact]
    public void PrimitiveCollidersFitTheBuiltinMeshes()
    {
        var (menu, document, _, _) = Make();
        var box = Collider(document, menu.Create(EntityTemplates.Get("Cube"), null));
        var sphere = Collider(document, menu.Create(EntityTemplates.Get("Sphere"), null));
        Assert.Equal([1, 1, 1], Numbers(box, "size"));
        Assert.Equal([0.5], Numbers(sphere, "radius"));
        foreach (var collider in new[] { box, sphere })
        {
            Assert.Equal([0, 0, 0], Numbers(collider, "center"));
            Assert.True(collider.Get("enabled")!.GetValue<bool>());
            Assert.False(collider.Get("isTrigger")!.GetValue<bool>());
            Assert.Null(collider.Get("material"));
        }
    }

    [Fact]
    public void UndoRemovesThePrimitiveWithItsColliderAtOnce()
    {
        var (menu, document, stack, _) = Make();
        foreach (var (name, type) in new[] { ("Cube", "BoxCollider"), ("Sphere", "SphereCollider") })
        {
            var before = document.EntityCount;
            var id = menu.Create(EntityTemplates.Get(name), null);
            stack.Undo();
            Assert.Equal(before, document.EntityCount);
            Assert.False(document.Contains(id));
            stack.Redo();
            Assert.Equal(before + 1, document.EntityCount);
            Assert.Equal(type, Collider(document, id).TypeName);
        }
    }

    // 書き忘れた値は、読むときに既定値で埋まる。値を変えた組が無いと、書き忘れを見つけられない。
    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void CreatedPrimitivesSurviveSaveAndLoad(bool changeValues)
    {
        var (menu, document, _, _) = Make();
        var cube = menu.Create(EntityTemplates.Get("Cube"), null);
        var sphere = menu.Create(EntityTemplates.Get("Sphere"), null);
        if (changeValues)
        {
            document.SetFields(cube, "BoxCollider",
                [("size", new JsonArray(2, 3, 4)), ("center", Vector(0.1f, 0.2f, 0.3f)), ("isTrigger", JsonValue.Create(true))]);
            document.SetFields(sphere, "SphereCollider",
                [("radius", JsonValue.Create(1.25)), ("center", Vector(0.4f, 0.5f, 0.6f)), ("isTrigger", JsonValue.Create(true))]);
        }

        var yaml = SceneYaml.Write(document, Schema);
        var reloaded = new SceneDocument();
        reloaded.ReplaceAll(SceneYaml.Read(yaml, Schema));

        Assert.Equal(yaml, SceneYaml.Write(reloaded, Schema));
        foreach (var id in new[] { cube, sphere })
        {
            // シーンのファイルは、コンポーネントを型名の順に書く。並びは比べず、組と値を比べる。
            var before = document.Find(id)!.Components.OrderBy(c => c.TypeName, StringComparer.Ordinal).ToList();
            var after = reloaded.Find(id)!.Components.OrderBy(c => c.TypeName, StringComparer.Ordinal).ToList();
            Assert.Equal(before.Select(c => c.TypeName), after.Select(c => c.TypeName));
            foreach (var (left, right) in before.Zip(after))
            {
                Assert.Equal(left.Values.Keys.Order(), right.Values.Keys.Order());
                Assert.All(left.Values, value => Assert.True(JsonNode.DeepEquals(value.Value, right.Get(value.Key)),
                    $"{left.TypeName}.{value.Key}: {value.Value?.ToJsonString()} -> {right.Get(value.Key)?.ToJsonString()}"));
            }
        }
        if (changeValues)
        {
            var box = Collider(reloaded, cube);
            Assert.Equal([2, 3, 4], Numbers(box, "size"));
            Assert.Equal([0.1f, 0.2f, 0.3f], Numbers(box, "center"));
            Assert.True(box.Get("isTrigger")!.GetValue<bool>());
            var ball = Collider(reloaded, sphere);
            Assert.Equal([1.25], Numbers(ball, "radius"));
            Assert.Equal([0.4f, 0.5f, 0.6f], Numbers(ball, "center"));
            Assert.True(ball.Get("isTrigger")!.GetValue<bool>());
        }
    }

    private static ComponentData Collider(SceneDocument document, EntityId id)
    {
        return document.Find(id)!.Components.Single(c => c.TypeName.EndsWith("Collider", StringComparison.Ordinal));
    }

    // 読んだ値は float を double に広げた数になる。同じ数を入れて、丸めなしで比べられるようにする。
    private static JsonArray Vector(double x, double y, double z)
    {
        return new JsonArray(x, y, z);
    }

    private static double[] Numbers(ComponentData component, string field)
    {
        var value = component.Get(field)!;
        return [.. (value is JsonArray items ? items : new JsonArray(value.DeepClone()))
            .Select(item => double.Parse(item!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture))];
    }
}
