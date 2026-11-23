using System.Numerics;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;
using static SDEngine.Editor.Tests.Undo.TestScenes;

namespace SDEngine.Editor.Tests.Connection;

// FR-EDT-15 受け入れ条件 4: ギズモのドラッグ中に接続が切れたら、開始の値に戻り、Undo の項目が増えない。
public sealed class GizmoDisconnectTests
{
    private readonly TestTimeProvider _time = new();
    private readonly FakeRuntime _runtime = new();

    private static GizmoEntityState State(EntityId id, Vector3 position) => new()
    {
        Guid = id.ToString(),
        LocalPosition = ViewCameraState.WriteVector3(position),
        LocalRotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
        LocalScale = ViewCameraState.WriteVector3(Vector3.One),
    };

    private RuntimeConnectionManager ConnectedManager()
    {
        var manager = new RuntimeConnectionManager(_runtime.Launcher, _runtime.Endpoint, _time);
        manager.Start();
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        _runtime.CompleteInitialSync();
        Assert.Equal(ConnectionState.Connected, manager.State);
        return manager;
    }

    private void Drag(Action disconnect)
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        using var manager = ConnectedManager();
        var dragging = new List<bool>();
        using var session = new GizmoSession(document, stack, manager.Channel, dragging.Add);
        session.AttachConnection(manager);
        var sentBefore = _runtime.Endpoint.SentEnvelopes.Count;

        session.OnBegin(new GizmoBegin { Session = 1, Tool = GizmoTool.Move, Space = GizmoSpace.Global, Entities = [State(cube, Vector3.Zero)] });
        session.OnUpdate(new GizmoUpdate { Session = 1, Entities = [State(cube, new Vector3(3, 0, 0))] });
        Assert.Equal([3.0, 0, 0], Position(document, cube));

        disconnect();

        Assert.Equal([0.0, 0, 0], Position(document, cube));
        Assert.Equal(0, stack.UndoCount);
        Assert.False(stack.IsTransactionOpen);
        Assert.False(session.IsOpen);
        Assert.Equal([true, false], dragging);
        Assert.Equal(sentBefore, _runtime.Endpoint.SentEnvelopes.Count);
    }

    [Fact]
    public void DisconnectDuringGizmoDrag_RestoresBeginValues_AndAddsNoUndo() =>
        Drag(() => _runtime.Endpoint.RaiseDisconnected());

    [Fact]
    public void ProcessExitDuringGizmoDrag_RestoresBeginValues_AndAddsNoUndo() =>
        Drag(() => _runtime.Launcher.Process!.Exit(-1));
}
