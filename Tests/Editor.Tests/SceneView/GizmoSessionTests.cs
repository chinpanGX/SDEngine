using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;
using static SDEngine.Editor.Tests.Undo.TestScenes;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-05: ギズモのドラッグ 1 回を、エディタのデータと Undo にまとめる（GizmoBegin / GizmoUpdate / GizmoEnd / GizmoCancel）。
public sealed class GizmoSessionTests
{
    private static GizmoEntityState State(EntityId id, Vector3 position, Quaternion? rotation = null, Vector3? scale = null)
    {
        return new GizmoEntityState
        {
            Guid = id.ToString(),
            LocalPosition = ViewCameraState.WriteVector3(position),
            LocalRotation = ViewCameraState.WriteQuaternion(rotation ?? Quaternion.Identity),
            LocalScale = ViewCameraState.WriteVector3(scale ?? Vector3.One),
        };
    }

    private static GizmoBegin Begin(int session, params GizmoEntityState[] entities) =>
        new() { Session = session, Tool = GizmoTool.Move, Space = GizmoSpace.Global, Entities = entities };

    private static GizmoUpdate Update(int session, params GizmoEntityState[] entities) => new() { Session = session, Entities = entities };

    private static GizmoEnd End(int session, params GizmoEntityState[] entities) => new() { Session = session, Entities = entities };

    private static double[] SentPosition(SetFields message)
    {
        return [.. message.Fields!["localPosition"]!.AsArray().Select(node => node!.GetValue<double>())];
    }

    // 1: 開始、更新 5 回、終了で、Undo は 1 回分、終わりに 1 回だけ SetFields を送る。
    [Fact]
    public void BeginUpdatesAndEndMakeOneUndoEntryAndOneEcho()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        for (var i = 1; i <= 5; ++i)
        {
            session.OnUpdate(Update(1, State(cube, new Vector3(i, 0, 0))));
        }

        // ドラッグ中は、エディタのデータには反映するが、Undo には積まず、送り返さない。
        Assert.Equal([5.0, 0, 0], Position(document, cube));
        Assert.Equal(0, stack.UndoCount);
        Assert.Empty(channel.Sent<SetFields>());

        session.OnEnd(End(1, State(cube, new Vector3(5, 0, 0))));

        Assert.Equal(1, stack.UndoCount);
        var echo = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal(cube.ToString(), echo.Guid);
        Assert.Equal("Transform", echo.Component);
        Assert.Equal([5.0, 0, 0], SentPosition(echo));
        Assert.False(session.IsOpen);

        stack.Undo();
        Assert.Equal([0.0, 0, 0], Position(document, cube));
        stack.Redo();
        Assert.Equal([5.0, 0, 0], Position(document, cube));
    }

    // 2: 今開いているセッションでない Update は、値を変えない。
    [Fact]
    public void UpdateOfAnotherSessionIsIgnored()
    {
        var (document, cube) = OneEntity();
        var session = new GizmoSession(document, new UndoStack(), new FakeRuntimeChannel(connected: true));

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnUpdate(Update(2, State(cube, new Vector3(9, 9, 9))));

        Assert.Equal([0.0, 0, 0], Position(document, cube));
    }

    [Fact]
    public void UpdateOrEndWithoutBeginIsIgnored()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnUpdate(Update(1, State(cube, new Vector3(3, 0, 0))));
        session.OnEnd(End(1, State(cube, new Vector3(3, 0, 0))));

        Assert.Equal([0.0, 0, 0], Position(document, cube));
        Assert.Equal(0, stack.UndoCount);
        Assert.Empty(channel.SentEnvelopes);
    }

    // 3: 切断したら、開始の値に戻し、Undo を積まない。
    [Fact]
    public void DisconnectDuringDragRestoresBeginValuesAndAddsNoUndo()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var dragging = new List<bool>();
        var session = new GizmoSession(document, stack, channel, dragging.Add);

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnUpdate(Update(1, State(cube, new Vector3(3, 0, 0))));
        channel.RaiseDisconnected();

        Assert.Equal([0.0, 0, 0], Position(document, cube));
        Assert.Equal(0, stack.UndoCount);
        Assert.False(stack.IsTransactionOpen);
        Assert.False(session.IsOpen);
        Assert.Equal([true, false], dragging);
        Assert.Empty(channel.Sent<SetFields>());
    }

    // 4: 取りやめは、開始の値に戻し、Undo を積まず、開始の値をランタイムへ送る。
    [Fact]
    public void CancelRestoresBeginValuesAddsNoUndoAndSendsThemBack()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnUpdate(Update(1, State(cube, new Vector3(3, 0, 0))));
        session.OnCancel(new GizmoCancel { Session = 1 });

        Assert.Equal([0.0, 0, 0], Position(document, cube));
        Assert.Equal(0, stack.UndoCount);
        Assert.False(stack.IsTransactionOpen);
        var sent = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal([0.0, 0, 0], SentPosition(sent));
    }

    // 編集の命令（EditCommandBuilder）がつながっていても、ドラッグ中は送り返さず、終わりの 1 回だけ送る。
    [Fact]
    public void WithTheEditCommandBuilderAttachedTheDragIsNotEchoedUntilTheEnd()
    {
        var (document, cube) = OneEntity();
        var channel = new FakeRuntimeChannel(connected: true);
        using var builder = new EditCommandBuilder(document, channel);
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        for (var i = 1; i <= 3; ++i)
        {
            session.OnUpdate(Update(1, State(cube, new Vector3(i, 0, 0))));
        }
        Assert.Empty(channel.SentEnvelopes);

        session.OnEnd(End(1, State(cube, new Vector3(3, 0, 0))));
        var sent = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal([3.0, 0, 0], SentPosition(sent));

        // 取りやめも、開始の値を 1 回だけ送る（編集の命令と二重にしない）。
        session.OnBegin(Begin(2, State(cube, new Vector3(3, 0, 0))));
        session.OnUpdate(Update(2, State(cube, new Vector3(7, 0, 0))));
        session.OnCancel(new GizmoCancel { Session = 2 });
        Assert.Equal(2, channel.Sent<SetFields>().Count);
        Assert.Equal([3.0, 0, 0], SentPosition(channel.LastSent<SetFields>()));
    }

    // 複数のエンティティは、1 つの Undo と、1 つの Batch。
    [Fact]
    public void SeveralEntitiesMakeOneUndoEntryAndOneBatch()
    {
        var (document, first) = OneEntity();
        var second = EntityId.Parse("000000000000000000000000000000c2");
        var schema = SampleScenes.LoadSchema();
        document.CreateEntity(second, null, 1, [SampleScenes.Transform(schema, [0, 0, 0], [0, 0, 0, 1], [1, 1, 1])]);
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(Begin(1, State(first, Vector3.Zero), State(second, Vector3.Zero)));
        session.OnUpdate(Update(1, State(first, new Vector3(1, 0, 0)), State(second, new Vector3(0, 1, 0))));
        session.OnEnd(End(1, State(first, new Vector3(2, 0, 0)), State(second, new Vector3(0, 2, 0))));

        Assert.Equal(1, stack.UndoCount);
        var batch = Assert.Single(channel.Sent<Batch>());
        Assert.Equal(2, batch.Commands.Count);
        Assert.Equal([2.0, 0, 0], Position(document, first));
        Assert.Equal([0.0, 2, 0], Position(document, second));

        stack.Undo();
        Assert.Equal([0.0, 0, 0], Position(document, first));
        Assert.Equal([0.0, 0, 0], Position(document, second));
    }

    // 回転と拡大縮小も、Undo で開始の値に戻る。
    [Fact]
    public void RotationAndScaleAreAppliedAndUndone()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));
        var rotation = Quaternion.CreateFromAxisAngle(Vector3.UnitY, 0.5f);

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnEnd(End(1, State(cube, Vector3.Zero, rotation, new Vector3(2, 3, 4))));

        var transform = new TransformView(document.Find(cube)!.FindComponent("Transform")!);
        Assert.Equal(rotation.Y, transform.LocalRotation.Y, 1e-6f);
        Assert.Equal(new Vector3(2, 3, 4), transform.LocalScale);
        Assert.Equal(1, stack.UndoCount);

        stack.Undo();
        transform = new TransformView(document.Find(cube)!.FindComponent("Transform")!);
        Assert.Equal(Quaternion.Identity, transform.LocalRotation);
        Assert.Equal(Vector3.One, transform.LocalScale);
    }

    // 動かさずに終わったら、Undo は積まない。
    [Fact]
    public void EndWithoutAnyChangeAddsNoUndo()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnEnd(End(1, State(cube, Vector3.Zero)));

        Assert.Equal(0, stack.UndoCount);
    }

    [Fact]
    public void UnknownEntitiesAreSkipped()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));
        var unknown = EntityId.Parse("000000000000000000000000000000ff");

        session.OnBegin(Begin(1, State(cube, Vector3.Zero), State(unknown, Vector3.Zero)));
        session.OnUpdate(Update(1, State(cube, new Vector3(1, 0, 0)), State(unknown, new Vector3(1, 0, 0))));
        session.OnEnd(End(1, State(cube, new Vector3(1, 0, 0)), State(unknown, new Vector3(1, 0, 0))));

        Assert.Equal([1.0, 0, 0], Position(document, cube));
        Assert.Equal(1, stack.UndoCount);
    }

    // ドラッグの間は SyncSession の digest の確認を止めるための通知（開始 true、終了 false）。
    [Fact]
    public void DraggingFlagIsTrueOnlyWhileASessionIsOpen()
    {
        var (document, cube) = OneEntity();
        var dragging = new List<bool>();
        var session = new GizmoSession(document, new UndoStack(), new FakeRuntimeChannel(connected: true), dragging.Add);

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnEnd(End(1, State(cube, new Vector3(1, 0, 0))));
        session.OnBegin(Begin(2, State(cube, new Vector3(1, 0, 0))));
        session.OnCancel(new GizmoCancel { Session = 2 });

        Assert.Equal([true, false, true, false], dragging);
    }

    // ランタイムの側から来た変更の印（SceneChangedEventArgs.FromRuntime）は、BeginRuntimeOriginChange の中の変更だけに付く。
    [Fact]
    public void RuntimeOriginChangesAreMarkedOnlyInsideTheScope()
    {
        var (document, cube) = OneEntity();
        var marks = new List<bool>();
        document.Changed += (_, e) => marks.Add(e.FromRuntime);

        document.SetFields(cube, "Transform", [("localPosition", Vec3(1, 0, 0))]);
        using (document.BeginRuntimeOriginChange())
        {
            document.SetFields(cube, "Transform", [("localPosition", Vec3(2, 0, 0))]);
        }
        document.SetFields(cube, "Transform", [("localPosition", Vec3(3, 0, 0))]);

        Assert.Equal([false, true, false], marks);
    }

    // 受け手の登録: ルーター経由で 4 つのメッセージが届く。
    [Fact]
    public void AttachRoutesTheFourMessages()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        using var router = new RuntimeEventRouter(channel);
        new GizmoSession(document, stack, channel).Attach(router);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, GizmoBegin.MessageType, Begin(1, State(cube, Vector3.Zero))));
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, GizmoUpdate.MessageType, Update(1, State(cube, new Vector3(2, 0, 0)))));
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, GizmoEnd.MessageType, End(1, State(cube, new Vector3(2, 0, 0)))));

        Assert.Equal([2.0, 0, 0], Position(document, cube));
        Assert.Equal(1, stack.UndoCount);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, GizmoBegin.MessageType, Begin(2, State(cube, new Vector3(2, 0, 0)))));
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, GizmoCancel.MessageType, new GizmoCancel { Session = 2 }));
        Assert.False(stack.IsTransactionOpen);
    }

    // 開始の値がエディタの今の値と違うセッション（未確定の入力が確定したあとに届いた Begin）は、反映せず、End でエディタの値を送る。
    [Fact]
    public void BeginWithValueDifferentFromDocumentKeepsDocumentValueAndAddsNoUndo()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", new JsonArray(7.0, 0.0, 0.0))));
        var undoCount = stack.UndoCount;

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnUpdate(Update(1, State(cube, Vector3.Zero)));
        session.OnEnd(End(1, State(cube, Vector3.Zero)));

        Assert.Equal([7.0, 0, 0], Position(document, cube));
        Assert.Equal(undoCount, stack.UndoCount);
        var echo = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal([7.0, 0, 0], SentPosition(echo));
    }

    // 開始の値と同じ値で終わったドラッグは、Undo を積まない。
    [Fact]
    public void EndWithBeginValueAddsNoUndo()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnEnd(End(1, State(cube, Vector3.Zero)));

        Assert.Equal(0, stack.UndoCount);
    }

    // BeginTransaction が失敗した（別のドラッグが履歴を使っている）セッションも、End でエディタの値を送る。
    [Fact]
    public void IgnoredSessionSendsDocumentValuesOnEnd()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);
        using var other = stack.BeginTransaction("Other");

        session.OnBegin(Begin(1, State(cube, Vector3.Zero)));
        session.OnEnd(End(1, State(cube, new Vector3(4, 0, 0))));

        var echo = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal([0.0, 0, 0], SentPosition(echo));
        Assert.Equal([0.0, 0, 0], Position(document, cube));
    }
}
