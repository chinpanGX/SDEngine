using System.Globalization;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Prefab Mode: Prefab を開いて中身を編集し、戻る。自動保存と、保存していない変更の確認。</summary>
public sealed class PrefabStageTests
{
    private const string Transform = "Transform";

    [Fact]
    public void OpenAndBack_SwitchesHierarchyRoot()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var path = PrefabPath(ctx);
        var sceneName = ctx.Scene.DisplayName;
        var dirty = ctx.Scene.IsDirty;
        Assert.Contains("Ground", RootNames(ctx));
        Assert.Contains(ctx.Hierarchy.VisibleRows, row => row.IsSceneRow);

        Assert.True(ctx.Stage.Open(path));

        // Hierarchy は Prefab の中身だけ（シーンの行も、シーンのほかのエンティティも出ない）。
        string[] prefabRoots = ["Box"];
        Assert.True(ctx.Stage.IsOpen);
        Assert.Equal(prefabRoots, RootNames(ctx));
        Assert.DoesNotContain(ctx.Hierarchy.VisibleRows, row => row.IsSceneRow || row.Name == "Ground");
        Assert.Equal(Path.GetFileNameWithoutExtension(path), ctx.Stage.CurrentName);
        string[] crumbs = [sceneName, ctx.Stage.CurrentName!];
        Assert.Equal(crumbs, ctx.Stage.Breadcrumbs.Select(crumb => crumb.Name).ToArray());

        Assert.True(ctx.Stage.Close());

        Assert.False(ctx.Stage.IsOpen);
        Assert.Empty(ctx.Stage.Breadcrumbs);
        Assert.Contains("Ground", RootNames(ctx));
        Assert.Contains("Box", RootNames(ctx));
        Assert.Contains(ctx.Hierarchy.VisibleRows, row => row.IsSceneRow);
        Assert.NotNull(ctx.Entity("Box").PrefabLink);
        Assert.Equal(dirty, ctx.Scene.IsDirty);
        Assert.False(ctx.Prompt.WasAsked);
    }

    [Fact]
    public void AutoSaveOn_EditWritesThePrefab_AndTheSceneInstanceFollows()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var path = PrefabPath(ctx);
        Assert.True(ctx.Stage.AutoSave);
        Assert.True(ctx.Stage.Open(path));

        ctx.Edit("Box", Transform, "localPosition.0", 30f);

        // 閉じる前に、もうファイルに書かれている。
        Assert.Equal(30, X(ctx.ReadPrefab(path).Root));
        Assert.False(ctx.Scene.IsDirty);

        Assert.True(ctx.Stage.Close());

        Assert.False(ctx.Prompt.WasAsked);
        Assert.Equal(30, X(ctx.Entity("Box")));
        Assert.NotNull(ctx.Entity("Box").PrefabLink);
        Assert.Contains("Ground", RootNames(ctx));
    }

    [Fact]
    public void AutoSaveOff_CloseWithChanges_DiscardKeepsFile()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var path = PrefabPath(ctx);
        var original = X(ctx.Entity("Box"));
        ctx.Stage.AutoSave = false;
        Assert.True(ctx.Stage.Open(path));
        var before = ctx.Files.Read(path);
        ctx.Edit("Box", Transform, "localPosition.0", 30f);
        Assert.Equal(before, ctx.Files.Read(path));
        ctx.Prompt.Answer = UnsavedChoice.DontSave;

        Assert.True(ctx.Stage.Close());

        Assert.True(ctx.Prompt.WasAsked);
        Assert.Equal(before, ctx.Files.Read(path));
        Assert.False(ctx.Stage.IsOpen);
        Assert.Equal(original, X(ctx.Entity("Box")));
    }

    [Fact]
    public void AutoSaveOff_CloseWithChanges_CancelStaysOpen_AndSaveWrites()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var path = PrefabPath(ctx);
        ctx.Stage.AutoSave = false;
        Assert.True(ctx.Stage.Open(path));
        var before = ctx.Files.Read(path);
        ctx.Edit("Box", Transform, "localPosition.0", 30f);

        ctx.Prompt.Answer = UnsavedChoice.Cancel;
        Assert.False(ctx.Stage.Close());
        Assert.True(ctx.Stage.IsOpen);
        Assert.Equal(before, ctx.Files.Read(path));

        ctx.Prompt.Answer = UnsavedChoice.Save;
        Assert.True(ctx.Stage.Close());
        Assert.False(ctx.Stage.IsOpen);
        Assert.Equal(30, X(ctx.ReadPrefab(path).Root));
        Assert.Equal(30, X(ctx.Entity("Box")));
    }

    [Fact]
    public void UndoHistory_IsSeparate_AndComesBackOnClose()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        ctx.Edit("Ground", Transform, "localPosition.0", 5f);
        var count = ctx.Undo.UndoCount;

        Assert.True(ctx.Stage.Open(PrefabPath(ctx)));
        Assert.Equal(0, ctx.Undo.UndoCount);
        Assert.True(ctx.Stage.Close());

        // Prefab を書いていないので、シーンの履歴がそのまま戻る。
        Assert.Equal(count, ctx.Undo.UndoCount);
        ctx.Undo.Undo();
        Assert.NotEqual(5, X(ctx.Entity("Ground")));
    }

    [Fact]
    public void HierarchyArrowAndInspectorOpen_OpenTheSourcePrefab()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");

        Assert.True(ctx.Hierarchy.OpenPrefab(ctx.Row("Box")));
        Assert.True(ctx.Stage.IsOpen);
        Assert.True(ctx.Stage.Close());
        Assert.False(ctx.Hierarchy.OpenPrefab(ctx.Row("Ground")));

        var inspector = ctx.InspectorFor("Box", stage: ctx.Stage);
        Assert.True(inspector.PrefabHeader!.OpenCommand.CanExecute(null));
        inspector.PrefabHeader.OpenCommand.Execute(null);
        Assert.True(ctx.Stage.IsOpen);
    }

    private static string PrefabPath(PrefabTestContext ctx)
    {
        return ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
    }

    /// <summary>Hierarchy に出ている行のうち、最上位のエンティティの名前。</summary>
    private static string[] RootNames(PrefabTestContext ctx)
    {
        return [.. ctx.Hierarchy.VisibleRows.Where(row => !row.IsSceneRow && ctx.Scene.Roots.Contains(row.Id)).Select(row => row.Name)];
    }

    private static double X(EntityData entity)
    {
        return double.Parse(entity.FindComponent(Transform)!.Get("localPosition")![0]!.ToJsonString(), CultureInfo.InvariantCulture);
    }
}
