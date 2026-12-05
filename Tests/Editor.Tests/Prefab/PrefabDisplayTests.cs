using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>インスタンスの表示: Hierarchy の行の Prefab の状態と、Inspector の Prefab の行。</summary>
public sealed class PrefabDisplayTests
{
    [Fact]
    public void InstanceRows_HavePrefabState_PlainEntityDoesNot()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", child: "Lid");

        Assert.Equal(PrefabState.Root, ctx.Row("Box").PrefabState);
        Assert.Equal(PrefabState.Inside, ctx.Row("Lid").PrefabState);
        Assert.Equal(PrefabState.None, ctx.Row("Ground").PrefabState);
    }

    [Fact]
    public void InstancePlacedUnderAPlainEntity_IsStillARoot_AndUndoRedoKeepsTheState()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", child: "Lid");
        var hierarchy = ctx.Hierarchy;
        var guid = ctx.Entity("Box").PrefabLink!.Instance.SourcePrefab;
        ctx.Scene.DestroyEntity(ctx.Entity("Box").Id);

        var root = ctx.Place(guid, ctx.Entity("Ground").Id);

        Assert.Equal(PrefabState.Root, hierarchy.FindRow(root)!.PrefabState);
        Assert.Equal(PrefabState.Inside, ctx.Row("Lid").PrefabState);

        ctx.Undo.Undo();
        ctx.Undo.Redo();

        Assert.Equal(PrefabState.Root, hierarchy.FindRow(root)!.PrefabState);
        Assert.Equal(PrefabState.Inside, ctx.Row("Lid").PrefabState);
    }

    [Fact]
    public void InstanceWhoseSourcePrefabIsGone_IsMissing()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", child: "Lid");

        ctx.Hierarchy.PrefabExists = _ => false;

        Assert.Equal(PrefabState.Missing, ctx.Row("Box").PrefabState);
        Assert.Equal(PrefabState.Missing, ctx.Row("Lid").PrefabState);
        Assert.Equal(PrefabState.None, ctx.Row("Ground").PrefabState);
    }

    [Fact]
    public void SourcePrefabDeletedWhileOpen_BecomesMissingAfterRefresh_AndComesBack()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", child: "Lid");
        var hierarchy = ctx.Hierarchy;
        var prefab = ctx.Files.Full("Assets/Box.prefab");
        var content = File.ReadAllBytes(prefab);
        var meta = File.ReadAllBytes(prefab + ".meta");

        // 外部で消された: 表を作り直してから、行を決め直す（ファイル監視の通知が呼ぶ順）。
        File.Delete(prefab);
        File.Delete(prefab + ".meta");
        ctx.Files.Database.Refresh();
        hierarchy.RefreshPrefabStates();

        Assert.Equal(PrefabState.Missing, ctx.Row("Box").PrefabState);
        Assert.Equal(PrefabState.Missing, ctx.Row("Lid").PrefabState);

        File.WriteAllBytes(prefab, content);
        File.WriteAllBytes(prefab + ".meta", meta);
        ctx.Files.Database.Refresh();
        hierarchy.RefreshPrefabStates();

        Assert.Equal(PrefabState.Root, ctx.Row("Box").PrefabState);
        Assert.Equal(PrefabState.Inside, ctx.Row("Lid").PrefabState);
    }

    [Fact]
    public void Select_SelectsSourcePrefabInProject()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var header = ctx.InspectorFor("Box").PrefabHeader;
        Assert.NotNull(header);
        Assert.True(header.SelectCommand.CanExecute(null));

        header.SelectCommand.Execute(null);

        Assert.Equal("Assets/Box.prefab", ctx.AssetSelection.Path);
    }

    [Fact]
    public void InsideEntity_AlsoHasThePrefabHeader_PlainEntityDoesNot()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", child: "Lid");

        Assert.NotNull(ctx.InspectorFor("Lid").PrefabHeader);
        Assert.Null(ctx.InspectorFor("Ground").PrefabHeader);
    }

    [Fact]
    public void OpenAndOverrides_AreDisabled()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var header = ctx.InspectorFor("Box").PrefabHeader!;

        Assert.False(header.OpenCommand.CanExecute(null));
        Assert.False(header.OverridesCommand.CanExecute(null));
    }

    [Fact]
    public void PrefabSelectedInProject_ShowsOpenPrefab_Disabled()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var inspector = ctx.InspectorFor("Ground");

        ctx.AssetSelection.Select("Assets/Box.prefab");

        var asset = Assert.IsType<PrefabAssetInspectorViewModel>(inspector.AssetInfo);
        Assert.Equal("Prefab", asset.KindName);
        Assert.False(asset.OpenPrefabCommand.CanExecute(null));
    }
}
