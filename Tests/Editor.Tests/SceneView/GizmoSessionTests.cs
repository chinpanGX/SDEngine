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

// ギズモのドラッグ 1 回を、エディタのデータと Undo にまとめる（GizmoBegin / GizmoUpdate / GizmoEnd / GizmoCancel）。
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

    // ここから下は、UI のつまみのドラッグ（Rect Transform の 4 つの値）。Transform と同じ処理を通る。
    private static readonly EntityId s_panel = EntityId.Parse("000000000000000000000000000000d1");

    private static readonly string[] s_rectFields = ["anchorMin", "anchorMax", "anchoredPosition", "sizeDelta"];

    /// <summary>既定の Rect Transform（アンカー (0.5, 0.5)、位置 (0, 0)、大きさ (100, 100)）を持つエンティティ 1 つのシーン。</summary>
    private static (SceneDocument Document, EntityId Entity) OneRect()
    {
        var document = new SceneDocument();
        document.CreateEntity(s_panel, null, 0, [
            SampleScenes.Transform(SampleScenes.LoadSchema(), [0, 0, 0], [0, 0, 0, 1], [1, 1, 1]), RectTransformFixture.Rect()]);
        return (document, s_panel);
    }

    /// <summary>右の辺のドラッグの値。位置と大きさの x だけが、既定の値から変わる。</summary>
    private static GizmoRectState Rect(EntityId id, float anchoredX = 0, float sizeX = 100)
    {
        return new GizmoRectState
        {
            Guid = id.ToString(),
            AnchorMin = RectTransformFixture.Vec(0.5f, 0.5f),
            AnchorMax = RectTransformFixture.Vec(0.5f, 0.5f),
            AnchoredPosition = RectTransformFixture.Vec(anchoredX, 0),
            SizeDelta = RectTransformFixture.Vec(sizeX, 100),
        };
    }

    private static GizmoBegin BeginRect(int session, GizmoRectState rect) =>
        new() { Session = session, Tool = GizmoTool.Move, Space = GizmoSpace.Global, Rects = [rect] };

    private static GizmoUpdate UpdateRect(int session, GizmoRectState rect) => new() { Session = session, Rects = [rect] };

    private static GizmoEnd EndRect(int session, GizmoRectState rect) => new() { Session = session, Rects = [rect] };

    private static double[] RectField(SceneDocument document, EntityId entity, string field)
    {
        var array = (JsonArray)document.Find(entity)!.FindComponent("RectTransform")!.Get(field)!;
        return [.. array.Select(node => node!.GetValue<double>())];
    }

    private static void AssertRect(SceneDocument document, EntityId entity, double anchoredX, double sizeX)
    {
        Assert.Equal([0.5, 0.5], RectField(document, entity, "anchorMin"));
        Assert.Equal([0.5, 0.5], RectField(document, entity, "anchorMax"));
        Assert.Equal([anchoredX, 0.0], RectField(document, entity, "anchoredPosition"));
        Assert.Equal([sizeX, 100.0], RectField(document, entity, "sizeDelta"));
    }

    [Fact]
    public void RectDragIsOneUndo()
    {
        var (document, panel) = OneRect();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(BeginRect(1, Rect(panel)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 10, 120)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 15, 130)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 20, 140)));

        AssertRect(document, panel, 20, 140);
        Assert.Equal(0, stack.UndoCount);
        Assert.Empty(channel.Sent<SetFields>());

        session.OnEnd(EndRect(1, Rect(panel, 20, 140)));

        Assert.Equal(1, stack.UndoCount);
        var echo = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal(panel.ToString(), echo.Guid);
        Assert.Equal("RectTransform", echo.Component);
        Assert.Equal(s_rectFields.Order(), echo.Fields!.AsObject().Select(field => field.Key).Order());
        Assert.Equal([140.0, 100.0], echo.Fields!["sizeDelta"]!.AsArray().Select(node => node!.GetValue<double>()));
        Assert.False(session.IsOpen);

        stack.Undo();
        AssertRect(document, panel, 0, 100);
        stack.Redo();
        AssertRect(document, panel, 20, 140);
    }

    [Fact]
    public void RectDragWithoutMovementAddsNoUndo()
    {
        var (document, panel) = OneRect();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));

        session.OnBegin(BeginRect(1, Rect(panel)));
        session.OnUpdate(UpdateRect(1, Rect(panel)));
        session.OnEnd(EndRect(1, Rect(panel)));

        Assert.Equal(0, stack.UndoCount);
        Assert.False(stack.IsTransactionOpen);
        AssertRect(document, panel, 0, 100);
    }

    [Fact]
    public void RectCancelRollsBack()
    {
        var (document, panel) = OneRect();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(BeginRect(1, Rect(panel)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 20, 140)));
        session.OnCancel(new GizmoCancel { Session = 1 });

        AssertRect(document, panel, 0, 100);
        Assert.Equal(0, stack.UndoCount);
        Assert.False(stack.IsTransactionOpen);
        var sent = Assert.Single(channel.Sent<SetFields>());
        Assert.Equal("RectTransform", sent.Component);
        Assert.Equal([100.0, 100.0], sent.Fields!["sizeDelta"]!.AsArray().Select(node => node!.GetValue<double>()));
        Assert.Equal([0.0, 0.0], sent.Fields!["anchoredPosition"]!.AsArray().Select(node => node!.GetValue<double>()));
    }

    [Fact]
    public void RectDisconnectRollsBack()
    {
        var (document, panel) = OneRect();
        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        var session = new GizmoSession(document, stack, channel);

        session.OnBegin(BeginRect(1, Rect(panel)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 20, 140)));
        channel.RaiseDisconnected();

        AssertRect(document, panel, 0, 100);
        Assert.Equal(0, stack.UndoCount);
        Assert.False(session.IsOpen);
        Assert.Empty(channel.Sent<SetFields>());
    }

    [Fact]
    public void RectEditedDuringTheDragWins()
    {
        var (document, panel) = OneRect();
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));

        session.OnBegin(BeginRect(1, Rect(panel)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 10, 120)));
        // Inspector の確定に当たる、ドラッグの外からの変更。
        document.SetFields(panel, "RectTransform", [("sizeDelta", RectTransformFixture.Vec(300, 100))]);
        session.OnUpdate(UpdateRect(1, Rect(panel, 20, 140)));
        session.OnEnd(EndRect(1, Rect(panel, 20, 140)));

        AssertRect(document, panel, 10, 300);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void TargetDeletedDuringTheDragDoesNotThrow(bool deleteParent)
    {
        var document = new SceneDocument();
        var canvas = document.AddUi("Canvas", null, RectTransformFixture.Rect()).Id;
        var panel = document.AddUi("Panel", canvas, RectTransformFixture.Rect()).Id;
        var stack = new UndoStack();
        var session = new GizmoSession(document, stack, new FakeRuntimeChannel(connected: true));

        session.OnBegin(BeginRect(1, Rect(panel)));
        session.OnUpdate(UpdateRect(1, Rect(panel, 10, 120)));
        document.DestroyEntity(deleteParent ? canvas : panel);

        var exception = Record.Exception(() =>
        {
            session.OnUpdate(UpdateRect(1, Rect(panel, 20, 140)));
            session.OnEnd(EndRect(1, Rect(panel, 20, 140)));
        });

        Assert.Null(exception);
        Assert.False(session.IsOpen);
        Assert.False(stack.IsTransactionOpen);
    }

    [Fact]
    public void RectDragOnPrefabInstanceRecordsOnlyChangedFields()
    {
        using var ctx = SDEngine.Editor.Tests.PrefabFiles.PrefabTestContext.WithInstance("Box", null, RectTransformFixture.Rect());
        var box = ctx.Entity("Box").Id;
        var session = new GizmoSession(ctx.Scene, ctx.Undo, new FakeRuntimeChannel(connected: true));

        session.OnBegin(BeginRect(1, Rect(box)));
        session.OnUpdate(UpdateRect(1, Rect(box, 10, 120)));
        session.OnEnd(EndRect(1, Rect(box, 20, 140)));

        string[] rectPaths = ["m_AnchorMin", "m_AnchorMax", "m_AnchoredPosition", "m_SizeDelta", "m_Pivot"];
        var recorded = ctx.Instance("Box").Modifications
            .Where(modification => rectPaths.Any(path => modification.PropertyPath.StartsWith(path + ".", StringComparison.Ordinal)))
            .ToDictionary(modification => modification.PropertyPath, modification => modification.Value);
        Assert.Equal(["m_AnchoredPosition.x", "m_SizeDelta.x"], recorded.Keys.Order());
        Assert.Equal("20", recorded["m_AnchoredPosition.x"]);
        Assert.Equal("140", recorded["m_SizeDelta.x"]);
    }
}
