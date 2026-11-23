using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Placement;

// FR-PLC-05（L2-i。D-TST-09）。ギズモ、Inspector の数値入力、複製の 3 つの手段のあとに Undo と Redo をしたとき、
// 実際の Runtime.exe --null-render のワールドも戻ることを、DumpWorld{guid} の答えで確かめる。描いた結果は確かめないので、GPU もデスクトップも要らない（D-TST-10）。
public sealed class TransformEditUndoIntegrationTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    private static GizmoEntityState State(EntityId id, Vector3 position)
    {
        return new GizmoEntityState
        {
            Guid = id.ToString(),
            LocalPosition = ViewCameraState.WriteVector3(position),
            LocalRotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
            LocalScale = ViewCameraState.WriteVector3(Vector3.One),
        };
    }

    // 条件が成り立つまで DumpWorld を繰り返す（SetFields などはフレームの頭で適用されるので、すぐには見えない）。
    private static async Task<DumpWorldResult> WaitForWorldAsync(RuntimeQueryClient client, EntityId id, Func<DumpWorldResult, bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        DumpWorldResult? last = null;
        while (DateTime.UtcNow < deadline)
        {
            last = await client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld { Guid = id.ToString() });
            if (condition(last))
            {
                return last;
            }
            await Task.Delay(50);
        }
        throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に、ランタイムのワールドが条件を満たさなかった: {what}（最後の答え: {last?.Components?.ToJsonString()}）");
    }

    private static Func<DumpWorldResult, bool> Transform(string field, Vector3 value)
    {
        double[] want = [value.X, value.Y, value.Z];
        return result =>
        {
            var actual = result.Found ? result.Components?["Transform"]?[field] : null;
            return actual is JsonArray array
                && array.Count == want.Length
                && array.Zip(want).All(pair => Math.Abs(pair.First!.GetValue<double>() - pair.Second) < 1e-4);
        };
    }

    [Fact]
    public async Task GizmoNumericInputAndDuplicate_UndoAndRedo_AreReflectedInTheRuntimeWorld()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        var cube = EntityId.NewId();
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create("Cube"));
        scene.CreateEntity(cube, null, 0, [info, ComponentData.CreateDefault(schema, "Transform")]);

        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render"]);
        using var session = new SyncSession(
            manager.Channel, scene, schema, null, TimeProvider.System,
            new SyncSessionOptions { DigestInterval = TimeSpan.FromMilliseconds(200) });
        manager.AttachSync(session);
        using var edits = new EditCommandBuilder(scene, session);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        await WaitForWorldAsync(client, cube, result => result.Found, "最初の同期");

        var stack = new UndoStack();
        var selection = new SelectionService();
        var origin = Vector3.Zero;

        // 1. ギズモ: ドラッグ（Begin、Update、End）のあと、Undo で原点、Redo で終了の値に戻る。
        var gizmo = new GizmoSession(scene, stack, session);
        gizmo.OnBegin(new GizmoBegin { Session = 1, Tool = GizmoTool.Move, Space = GizmoSpace.Global, Entities = [State(cube, Vector3.Zero)] });
        gizmo.OnUpdate(new GizmoUpdate { Session = 1, Entities = [State(cube, new Vector3(1, 0, 0))] });
        gizmo.OnEnd(new GizmoEnd { Session = 1, Entities = [State(cube, new Vector3(2, 0, 0))] });
        Assert.Equal(1, stack.UndoCount);
        var moved = new Vector3(2, 0, 0);
        await WaitForWorldAsync(client, cube, Transform("localPosition", moved), "ギズモのあと");
        stack.Undo();
        await WaitForWorldAsync(client, cube, Transform("localPosition", origin), "ギズモの Undo");
        stack.Redo();
        await WaitForWorldAsync(client, cube, Transform("localPosition", moved), "ギズモの Redo");
        stack.Undo();
        await WaitForWorldAsync(client, cube, Transform("localPosition", origin), "ギズモの Redo のあとの Undo");

        // 2. Inspector の数値入力: 確定 1 回が Undo 1 回。拡大で確かめる。
        using var inspector = new InspectorViewModel(scene, selection, stack, schema);
        selection.Set([cube], cube);
        var undoBefore = stack.UndoCount;
        inspector.Transform!.Scale.X.Commit(2.0f);
        Assert.Equal(undoBefore + 1, stack.UndoCount);
        var scaled = new Vector3(2, 1, 1);
        await WaitForWorldAsync(client, cube, Transform("localScale", scaled), "数値入力のあと");
        stack.Undo();
        await WaitForWorldAsync(client, cube, Transform("localScale", Vector3.One), "数値入力の Undo");
        stack.Redo();
        await WaitForWorldAsync(client, cube, Transform("localScale", scaled), "数値入力の Redo");

        // 3. 複製（Ctrl+D が呼ぶ DuplicateCommand）: Undo でランタイムから消え、Redo で同じ GUID で戻る。
        selection.Set([cube], cube);
        undoBefore = stack.UndoCount;
        new DuplicateCommand(scene, selection, stack).Execute(null);
        Assert.Equal(undoBefore + 1, stack.UndoCount);
        var copy = Assert.Single(selection.Selected);
        Assert.NotEqual(cube, copy);
        await WaitForWorldAsync(client, copy, result => result.Found && result.EntityCount == 2, "複製のあと");
        stack.Undo();
        await WaitForWorldAsync(client, copy, result => !result.Found, "複製の Undo");
        stack.Redo();
        await WaitForWorldAsync(client, copy, result => result.Found && result.EntityCount == 2, "複製の Redo");

        Assert.Equal(SyncState.Synced, session.State);
    }
}
