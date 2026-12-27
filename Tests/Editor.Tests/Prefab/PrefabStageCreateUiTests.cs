using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Prefab Mode で UI の項目を作る。Prefab は根が 1 つなので、Canvas は根の子になり、ファイルに書かれる。</summary>
public sealed class PrefabStageCreateUiTests
{
    private static readonly string[] BoxOnly = ["Box"];
    private static readonly string[] BoxCanvasImage = ["Box", "Box/Canvas", "Box/Canvas/Image"];

    private static (CreateMenuViewModel Menu, string Path) Open(PrefabTestContext context)
    {
        var path = context.PathOfGuid(context.Instance("Box").SourcePrefab)!;
        Assert.True(context.Stage.Open(path));
        var menu = new CreateMenuViewModel(context.Scene, context.Selection, context.Undo, PrefabTestContext.Schema) { PrefabStage = context.Stage };
        return (menu, path);
    }

    // 全エンティティの、根からの名前の道筋。
    private static string[] Paths(IEnumerable<EntityData> entities)
    {
        var byId = entities.ToDictionary(entity => entity.Id);
        string PathOf(EntityData entity) =>
            entity.Parent is { } parent ? PathOf(byId[parent]) + "/" + PrefabTestContext.NameOf(entity) : PrefabTestContext.NameOf(entity);
        return [.. entities.Select(PathOf)];
    }

    private static string[] FilePaths(PrefabTestContext context, string path) => Paths(context.ReadPrefab(path).Entities);

    [Fact]
    public void ImageInPrefabPutsTheCanvasUnderTheRoot()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var (menu, path) = Open(context);

        menu.Create(EntityTemplates.Get("Image"), null);

        Assert.Equal(BoxCanvasImage, Paths(context.Scene.Entities()));
        Assert.Equal(BoxCanvasImage, FilePaths(context, path));
        Assert.Empty(context.Warnings);
    }

    [Fact]
    public void CanvasItemInPrefabGoesUnderTheRoot()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var (menu, path) = Open(context);

        menu.Create(EntityTemplates.Get("Canvas"), null);

        string[] expected = ["Box", "Box/Canvas"];
        Assert.Equal(expected, Paths(context.Scene.Entities()));
        Assert.Equal(expected, FilePaths(context, path));
        Assert.Empty(context.Warnings);
    }

    [Fact]
    public void UndoInPrefabRemovesBothFromTheFile()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var (menu, path) = Open(context);
        menu.Create(EntityTemplates.Get("Image"), null);
        var ids = context.Scene.Entities().Select(entity => entity.Id).ToList();
        Assert.Equal(1, context.Undo.UndoCount);

        context.Undo.Undo();
        Assert.Equal(BoxOnly, Paths(context.Scene.Entities()));
        Assert.Equal(BoxOnly, FilePaths(context, path));

        context.Undo.Redo();
        Assert.Equal(ids, context.Scene.Entities().Select(entity => entity.Id));
        Assert.Equal(BoxCanvasImage, FilePaths(context, path));
        Assert.Empty(context.Warnings);
    }

    [Fact]
    public void ExistingCanvasInPrefabIsReused()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var (menu, path) = Open(context);
        var canvas = menu.Create(EntityTemplates.Get("Canvas"), null);
        context.Selection.Set([], null);

        var text = menu.Create(EntityTemplates.Get("Text"), null);

        string[] expected = ["Box", "Box/Canvas", "Box/Canvas/Text"];
        Assert.Equal(canvas, context.Scene.Parent(text));
        Assert.Equal(expected, Paths(context.Scene.Entities()));
        Assert.Equal(expected, FilePaths(context, path));
        Assert.Empty(context.Warnings);
    }

    [Fact]
    public void CreatedCanvasReachesTheSceneInstance()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var (menu, _) = Open(context);
        menu.Create(EntityTemplates.Get("Image"), null);

        Assert.True(context.Stage.Close());

        Assert.Equal(BoxCanvasImage, Paths(context.Scene.Entities()).Where(path => path.StartsWith("Box", StringComparison.Ordinal)));
        Assert.Same(context.Instance("Box"), context.Instance("Image"));
    }

    [Fact]
    public void AfterCloseTheCanvasIsCreatedAtTheTop()
    {
        using var context = PrefabTestContext.WithInstance("Box");
        var (menu, _) = Open(context);
        Assert.True(context.Stage.Close());

        menu.Create(EntityTemplates.Get("Image"), null);

        Assert.Null(context.Entity("Canvas").Parent);
        Assert.Equal(context.Entity("Canvas").Id, context.Entity("Image").Parent);
    }
}
