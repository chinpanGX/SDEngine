using System.Globalization;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>Prefab Variant。元の Prefab のインスタンス 1 つと、その上書きだけを持つ Prefab。</summary>
public sealed class PrefabVariantTests
{
    private const string Transform = "Transform";

    [Fact]
    public void Variant_KeepsOverriddenValue_FollowsOthers()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var boxPath = ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
        var variant = ctx.Creator.CreateVariant(boxPath, "Assets/Box Variant.prefab")!.Value;
        Assert.Equal("Assets/Box Variant.prefab", variant.Path);

        EditPrefab(ctx, variant.Path, "localScale.0", 2f);
        EditPrefab(ctx, boxPath, "localScale.0", 5f);
        EditPrefab(ctx, boxPath, "localPosition.1", 1f);

        // 元の Prefab は変わっている。Variant は、上書きした値だけが残る。
        Assert.Equal(5.0, Value(ctx.ReadPrefab(boxPath).Root, "localScale", 0));
        var root = ctx.ReadPrefab(variant.Path).Root;
        Assert.Equal(2.0, Value(root, "localScale", 0));
        Assert.Equal(1.0, Value(root, "localPosition", 1));
    }

    [Fact]
    public void VariantFile_HasPrefabInstance_NoGameObjects()
    {
        using var ctx = PrefabTestContext.WithInstance("Box", "Lid");
        var boxPath = ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
        var variant = ctx.Creator.CreateVariant(boxPath, "Assets/Box Variant.prefab")!.Value;
        EditPrefab(ctx, variant.Path, "localScale.0", 2f);

        var text = ctx.Files.Read(variant.Path);
        Assert.Single(Regex.Matches(text, "^PrefabInstance:", RegexOptions.Multiline));
        Assert.Contains("guid: " + ctx.Instance("Box").SourcePrefab, text, StringComparison.Ordinal);
        // GameObject のクラス ID は 1。stripped でないものは、行が fileID で終わる。
        Assert.Empty(Regex.Matches(text, @"^--- !u!1 &-?\d+$", RegexOptions.Multiline));
        Assert.DoesNotContain("\nGameObject:\n  m_Name", text, StringComparison.Ordinal);
    }

    [Fact]
    public void InstanceOfVariant_GetsTheVariantOverride_AfterReload()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var boxPath = ctx.PathOfGuid(ctx.Instance("Box").SourcePrefab)!;
        var variant = ctx.Creator.CreateVariant(boxPath, "Assets/Box Variant.prefab")!.Value;
        EditPrefab(ctx, variant.Path, "localScale.0", 2f);
        ctx.Scene.DestroyEntity(ctx.Entity("Box").Id);

        ctx.Place(variant.Guid.ToString(), null);

        Assert.Equal(variant.Guid.ToString(), ctx.Instance("Box").SourcePrefab);
        Assert.Equal(2.0, Value(ctx.Entity("Box"), "localScale", 0));
        Assert.Equal(2.0, Value(ctx.Reload().Single(entity => PrefabTestContext.NameOf(entity) == "Box"), "localScale", 0));
    }

    [Fact]
    public void CreatingFromAnInstance_WithVariantChosen_MakesAVariantThatHoldsTheOverrides()
    {
        using var ctx = PrefabTestContext.WithInstance("Box");
        var boxGuid = ctx.Instance("Box").SourcePrefab;
        ctx.Edit("Box", Transform, "localScale.0", 7f);
        ctx.Choice.Answer = PrefabCreateKind.Variant;

        var created = ctx.Creator.CreateFromEntity(ctx.Entity("Box"), "Assets")!.Value;

        Assert.Empty(ctx.Warnings);
        Assert.Equal("Assets/Box Variant.prefab", created.Path);
        // Variant の根は、元の Prefab のインスタンス。上書きは Variant に移り、シーンは Variant のインスタンスになる。
        var root = ctx.ReadPrefab(created.Path).Root;
        Assert.Equal(boxGuid, root.PrefabLink!.Instance.SourcePrefab);
        Assert.Equal(7.0, Value(root, "localScale", 0));
        Assert.Equal(created.Guid.ToString(), ctx.Instance("Box").SourcePrefab);
        Assert.Equal(7.0, Value(ctx.Entity("Box"), "localScale", 0));

        ctx.Undo.Undo();
        Assert.Equal(boxGuid, ctx.Instance("Box").SourcePrefab);
    }

    [Fact]
    public void CreateVariant_OfAMissingPrefab_WarnsAndWritesNothing()
    {
        using var ctx = PrefabTestContext.WithEntity("Box");

        Assert.Null(ctx.Creator.CreateVariant("Assets/None.prefab", "Assets/None Variant.prefab"));

        Assert.Single(ctx.Warnings);
        Assert.False(File.Exists(ctx.Files.Database.FullPath("Assets/None Variant.prefab")));
    }

    // Prefab Mode で開き、根の Transform を 1 つ変えて、閉じる（自動保存でファイルに書かれる）。
    private static void EditPrefab(PrefabTestContext ctx, string path, string field, float value)
    {
        Assert.True(ctx.Stage.Open(path));
        ctx.Edit("Box", Transform, field, value);
        Assert.True(ctx.Stage.Close());
    }

    private static double Value(EntityData entity, string field, int index)
    {
        return double.Parse(entity.FindComponent(Transform)!.Get(field)![index]!.ToJsonString(), CultureInfo.InvariantCulture);
    }
}
