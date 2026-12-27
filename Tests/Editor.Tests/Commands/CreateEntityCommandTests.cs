using System.Text.Json.Nodes;
using Xunit;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>Hierarchy の作成メニュー: 作成の Undo / Redo（同じ GUID）。</summary>
public sealed class CreateEntityCommandTests
{
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    public static TheoryData<string> Keys()
    {
        var data = new TheoryData<string>();
        // Canvas も一緒に作る項目は、EntityCreatorTests で見る。
        foreach (var template in EntityTemplates.All.Where(template => !template.NeedsCanvas))
        {
            data.Add(template.Key);
        }
        return data;
    }

    [Theory]
    [MemberData(nameof(Keys))]
    public void UndoRemovesAndRedoRestoresTheSameGuidAndComponents(string key)
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        var stack = new UndoStack();
        var menu = new CreateMenuViewModel(document, new SelectionService(), stack, Schema);
        var count = document.EntityCount;
        var id = menu.Create(EntityTemplates.Get(key), ids["A"]);
        var snapshot = document.Find(id)!.Components.Select(c => (c.TypeName, Json(c))).ToList();
        Assert.Equal(count + 1, document.EntityCount);

        stack.Undo();
        Assert.Equal(count, document.EntityCount);
        Assert.False(document.Contains(id));
        Assert.Empty(document.Children(ids["A"]));

        stack.Redo();
        Assert.Equal(count + 1, document.EntityCount);
        Assert.Equal(ids["A"], document.Find(id)!.Parent);
        Assert.Equal(snapshot, document.Find(id)!.Components.Select(c => (c.TypeName, Json(c))).ToList());
    }

    [Fact]
    public void RedoUsesTheValuesOfTheFirstDoNotEditsMadeAfterwards()
    {
        var (document, _) = TestScenes.Tree("Root");
        var id = EntityId.NewId();
        var command = new CreateEntityCommand(document, id, null, "Thing", EntityTemplates.Get("Cube").Build(Schema));
        command.Do();
        document.SetFields(id, "Transform", [("localPosition", JsonNode.Parse("[1,2,3]"))]);
        command.Undo();
        command.Do();
        var transform = new TransformView(document.Find(id)!.Components.Single(c => c.TypeName == "Transform"));
        Assert.Equal(System.Numerics.Vector3.Zero, transform.LocalPosition);
    }

    // 統合（L2-i のうち、通信までの部分）: 作成も Undo も Redo も、変更の通知から同じ道筋でランタイムへ送る。
    [Fact]
    public void CreateUndoAndRedoAreSentToTheRuntime()
    {
        var (document, _) = TestScenes.Tree("Root");
        var channel = new Fakes.FakeRuntimeChannel(connected: true);
        using var builder = new Core.Sync.EditCommandBuilder(document, channel);
        var stack = new UndoStack();
        var menu = new CreateMenuViewModel(document, new SelectionService(), stack, Schema);
        var id = menu.Create(EntityTemplates.Get("Cube"), null);
        Assert.Single(channel.Sent<Core.Protocol.CreateEntity>());
        stack.Undo();
        Assert.Single(channel.Sent<Core.Protocol.DestroyEntity>());
        stack.Redo();
        var created = channel.Sent<Core.Protocol.CreateEntity>();
        Assert.Equal(2, created.Count);
        Assert.Equal(created[0].Guid, created[1].Guid);
        Assert.Equal(id.ToString(), created[1].Guid);
    }

    [Fact]
    public void DoWithAnExistingIdThrowsAndKeepsTheScene()
    {
        var (document, ids) = TestScenes.Tree("Root");
        var command = new CreateEntityCommand(document, ids["Root"], null, "x", EntityTemplates.Get("Camera").Build(Schema));
        Assert.Throws<ArgumentException>(command.Do);
        Assert.Equal(1, document.EntityCount);
    }

    private static string Json(ComponentData component)
    {
        return string.Join(";", component.Values.OrderBy(pair => pair.Key).Select(pair => pair.Key + "=" + pair.Value?.ToJsonString()));
    }
}
