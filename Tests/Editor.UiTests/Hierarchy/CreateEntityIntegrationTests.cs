using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.UiTests.Hierarchy;

// Hierarchy の作成メニュー（L2-i）。作成、Undo、Redo が、実際の Runtime.exe --null-render のワールドに反映されることを、
// ランタイムが返す DigestResult の entityCount（と digest の一致）で確かめる。描いた結果は確かめないので、GPU もデスクトップも要らない。
public sealed class CreateEntityIntegrationTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [Fact]
    public Task CreateUndoRedo_AreReflectedInTheRuntimeWorld() => CreateUndoRedoAsync("Cube", countAfterCreate: 2);

    // Canvas の無いシーンの Image は、Canvas と 2 つを 1 回の Undo で作る。親子がつながらないと digest が合わない。
    [Fact]
    public Task CreateImageWithCanvas_IsReflectedInTheRuntimeWorld() => CreateUndoRedoAsync("Image", countAfterCreate: 3);

    private static async Task CreateUndoRedoAsync(string template, int countAfterCreate)
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create("Root"));
        scene.CreateEntity(EntityId.NewId(), null, 0, [info, ComponentData.CreateDefault(schema, "Transform")]);

        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render"]);
        using var session = new SyncSession(
            manager.Channel, scene, schema, null, TimeProvider.System,
            new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(200) });
        manager.AttachSync(session);
        using var edits = new EditCommandBuilder(scene, session);

        var results = new List<DigestResult>();
        var gate = new Lock();
        session.MessageReceived += envelope =>
        {
            if (envelope.Type == DigestResult.MessageType)
            {
                lock (gate)
                {
                    results.Add(envelope.ReadBody<DigestResult>());
                }
            }
        };
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

        await ExpectCountAsync(results, gate, 1, "最初の同期");

        var stack = new UndoStack();
        var menu = new CreateMenuViewModel(scene, new SelectionService(), stack, schema);
        menu.Create(EntityTemplates.Get(template), null);
        await ExpectCountAsync(results, gate, countAfterCreate, "作成");
        stack.Undo();
        await ExpectCountAsync(results, gate, 1, "Undo");
        stack.Redo();
        await ExpectCountAsync(results, gate, countAfterCreate, "Redo");
        Assert.Equal(SyncState.Synced, session.State);
    }

    // 操作のあとに届いた DigestResult だけを見る（古い結果を数えない）。
    private static async Task ExpectCountAsync(List<DigestResult> results, Lock gate, int expected, string what)
    {
        int from;
        lock (gate)
        {
            from = results.Count;
        }
        var deadline = DateTime.UtcNow + s_wait;
        while (true)
        {
            lock (gate)
            {
                if (results.Skip(from).Any(result => result.Match && result.EntityCount == expected))
                {
                    return;
                }
            }
            if (DateTime.UtcNow > deadline)
            {
                throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に、ランタイムのエンティティ数が {expected} で digest が一致しなかった: {what}");
            }
            await Task.Delay(50);
        }
    }
}
