using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Hierarchy;

// FR-PRJ-02 の受け入れ条件 2（L2-i。D-TST-09）。Project から Hierarchy へのドロップに相当する呼び出し（実際のドラッグとマウスは使わない）で、
// 実際の Runtime.exe にノード構成（QueryNodeTree。--null-render のランタイムは答えないので、PlacementIntegrationTests と同じ GPU の起動）を問い合わせてエンティティが作られ、ランタイムのワールドのエンティティ数が
// （DigestResult の entityCount と digest の一致で）増え、Undo で元に戻ることを確かめる。
public sealed class HierarchyDropIntegrationTests
{
    private const string ModelGuid = "b4a11e10000000000000000000000001";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [GpuDesktopFact]
    public async Task DroppingAModel_CreatesEntitiesInTheRuntimeWorld_AndUndoRemovesThem()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", System.Text.Json.Nodes.JsonValue.Create("Holder"));
        var holder = EntityId.NewId();
        scene.CreateEntity(holder, null, 0, [info, ComponentData.CreateDefault(schema, "Transform")]);

        // 一時のプロジェクト: Assets/Models/ に落とすモデル（Tests/Data/Placement/）を写す。
        using var project = TempFolder.Create();
        var models = Path.Combine(project.Path, "Assets", "Models");
        Directory.CreateDirectory(models);
        foreach (var file in Directory.GetFiles(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "Placement")))
        {
            File.Copy(file, Path.Combine(models, Path.GetFileName(file)));
        }
        var database = new AssetDatabase(project.Path);
        database.Refresh();

        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", "--test-mode", "--project-dir", project.Path]);
        using var session = new SyncSession(
            manager.Channel, scene, schema, null, TimeProvider.System,
            new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(200) });
        manager.AttachSync(session);
        using var queries = new RuntimeQueryService(manager.Channel);
        var undo = new UndoStack();
        var selection = new SelectionService();
        var warnings = new List<string>();
        var handler = new HierarchyDropHandler(
            scene,
            queries,
            new ModelEntityBuilder(scene, selection, undo, schema, database.GetSubAssets, warnings.Add),
            guid => AssetGuid.TryParse(guid, out var parsed) && database.TryGetPath(parsed, out var path) ? path : null,
            () => manager.State == ConnectionState.Connected,
            () => manager.State == ConnectionState.Connected,
            warnings.Add);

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
        await manager.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromSeconds(60));
        using var client = new RuntimeQueryClient(manager.Channel);
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach { ParentHwnd = parent.Handle.ToInt64(), Width = 800, Height = 600, Dpi = 96 });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, s_wait);
        // 操作のあとに届いた DigestResult だけを見る（古い結果を数えない）。
        async Task ExpectCountAsync(int expected, string what)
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

        await ExpectCountAsync(1, "最初の同期");

        var asset = new AssetDragData(AssetGuid.Parse(ModelGuid), AssetDragData.MainAssetFileId, AssetTypeResolver.Model);
        Assert.True(handler.CanDrop(asset, holder));
        var root = await handler.DropAsync(asset, holder);

        Assert.True(root is not null, string.Join(" / ", warnings));
        Assert.Empty(warnings);
        Assert.Equal(holder, scene.Find(root!.Value)!.Parent);
        var created = scene.EntityCount - 1;
        Assert.True(created >= 1, "モデルのノードからエンティティが作られていない");
        await ExpectCountAsync(1 + created, "ドロップ");

        undo.Undo();
        Assert.Equal(1, scene.EntityCount);
        await ExpectCountAsync(1, "Undo");
        Assert.Equal(SyncState.Synced, session.State);
    }
}
