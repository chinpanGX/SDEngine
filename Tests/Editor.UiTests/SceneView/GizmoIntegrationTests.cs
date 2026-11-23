using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// FR-SV-05 の受け入れ条件 1（L2。GPU と Debug Layer を有効にした本物の Runtime.exe。D-TST-10）。
// Cube 2 つ（(0, 0, 0)、(2, 0, 0)）を選び、Move ツールを Local / Global、Pivot / Center の 4 通りで使う。QueryGizmo で X 軸の画面位置を
// 問い合わせ、InjectInput（実際のマウスは使わない）でそこから右へドラッグする。届いた GizmoBegin / GizmoUpdate / GizmoEnd を
// Editor.Core の GizmoSession に通し、Transform が CPU の式（カメラの光線と、軸を含みカメラに向く平面）と 1e-5 以内で動くこと、
// Undo が 1 回分だけ積まれること、Y と Z が変わらないことを確かめる。
public sealed class GizmoIntegrationTests
{
    private const int Width = 800;
    private const int Height = 600;
    private const float CameraZ = -10f;
    private const double Tolerance = 1e-5;

    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(60);
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    private static InputEventMessage Mouse(InputEventKind kind, float x, float y) =>
        new() { Kind = kind, Button = InputMouseButton.Left, X = x, Y = y };

    private static Vector3 Position(SceneDocument document, EntityId id)
    {
        var data = document.Find(id)!.FindComponent("Transform")!;
        var values = ((JsonArray)data.Get("localPosition")!).Select(node => (float)node!.GetValue<double>()).ToArray();
        return new Vector3(values[0], values[1], values[2]);
    }

    private static (float X, float Y) ReadPoint(JsonNode? node)
    {
        var array = node!.AsArray();
        return (array[0]!.GetValue<float>(), array[1]!.GetValue<float>());
    }

    // カメラは (0, 0, -10) から +Z を見る（縦の画角 60 度、800 x 600）。画素を通る光線が、中心を通り、X 軸を含み、カメラに向く平面に当たる点の X。
    // ImGui は、マウスの位置を内部で丸める可能性があるので、入力の画素は整数で与える。
    private static double HitX(double pixelX, double pixelY, Vector3 center)
    {
        var tanHalf = Math.Tan(Math.PI / 6.0);
        var aspect = (double)Width / Height;
        var origin = new Vector3(0, 0, CameraZ);
        var direction = Vector3.Normalize(new Vector3(
            (float)(((pixelX / Width * 2.0) - 1.0) * tanHalf * aspect), (float)((1.0 - (pixelY / Height * 2.0)) * tanHalf), 1f));
        var toCenter = Vector3.Normalize(center - origin);
        // 平面の法線: 中心へ向かう向きの、X 軸と直角な成分。
        var normal = Vector3.Normalize(toCenter - (Vector3.UnitX * toCenter.X));
        var t = Vector3.Dot(center - origin, normal) / Vector3.Dot(direction, normal);
        return (origin + (direction * t)).X;
    }

    [GpuDesktopTheory]
    [InlineData(GizmoSpace.Global, GizmoPivot.Pivot)]
    [InlineData(GizmoSpace.Local, GizmoPivot.Pivot)]
    [InlineData(GizmoSpace.Global, GizmoPivot.Center)]
    [InlineData(GizmoSpace.Local, GizmoPivot.Center)]
    public async Task DraggingTheXAxis_MovesBothCubesAlongX_AndMakesOneUndoEntry(GizmoSpace space, GizmoPivot pivot)
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Tests", "Scenes", "picking_basic.scene")), schema));
        var cubeA = EntityId.Parse("a8000000000000000000000000000001");
        var cubeB = EntityId.Parse("a8000000000000000000000000000002");

        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", "--test-mode"]);
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System, new SyncSessionOptions());
        manager.AttachSync(session);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);

        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
        {
            ParentHwnd = parent.Handle.ToInt64(),
            Width = Width,
            Height = Height,
            Dpi = 96,
        });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, s_wait);
        client.Send(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
        {
            Position = ViewCameraState.WriteVector3(new Vector3(0, 0, CameraZ)),
            Rotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
            Speed = 2f,
            Distance = 10f,
        });
        client.Send(EnvelopeKind.Command, SetTool.MessageType, new SetTool { Tool = GizmoTool.Move, Pivot = pivot, Space = space });
        client.Send(EnvelopeKind.Command, SetSelection.MessageType, new SetSelection
        {
            Ids = [cubeA.ToString(), cubeB.ToString()],
            Primary = cubeA.ToString(),
        });

        // シーンが届いて、ギズモが出るまで待つ。
        QueryGizmoResult gizmo;
        var deadline = DateTime.UtcNow + s_wait;
        while (true)
        {
            gizmo = await client.AskAsync<QueryGizmo, QueryGizmoResult>(QueryGizmo.MessageType, new QueryGizmo { ViewId = 0 });
            if (gizmo.Visible)
            {
                break;
            }
            Assert.True(DateTime.UtcNow < deadline, "ギズモが出なかった（QueryGizmo の visible が false のまま）");
            await Task.Delay(100);
        }

        var (axisX, axisY) = ReadPoint(gizmo.XAxis);
        var startX = MathF.Round(axisX);
        var startY = MathF.Round(axisY);
        var endX = startX + 60f;

        var stack = new UndoStack();
        using var gizmoSession = new GizmoSession(scene, stack, session);
        var startA = Position(scene, cubeA);
        var startB = Position(scene, cubeB);
        // Pivot は主の選択（Cube A）の位置、Center は 2 つの箱（どちらも 1 m の立方体）を合わせた箱の中心。
        var center = pivot == GizmoPivot.Pivot ? startA : (startA + startB) / 2f;

        // ドラッグ: 軸の上へ動かし、押し、動かし、離す。ImGui が位置とボタンを別のフレームで受けるので、メッセージを分けて、間を空ける。
        async Task Inject(params InputEventMessage[] events)
        {
            client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput { Events = events });
            await Task.Delay(80);
        }

        await Inject(Mouse(InputEventKind.MouseMove, startX, startY));
        await Inject(Mouse(InputEventKind.MouseDown, startX, startY));
        for (var step = 1; step <= 4; step++)
        {
            await Inject(Mouse(InputEventKind.MouseMove, startX + (15f * step), startY));
        }
        await Inject(Mouse(InputEventKind.MouseUp, endX, startY));

        var end = await client.WaitForEventAsync<GizmoEnd>(GizmoEnd.MessageType, _ => true, s_wait);
        var begin = Assert.Single(client.Events<GizmoBegin>(GizmoBegin.MessageType));
        Assert.Equal(GizmoTool.Move, begin.Tool);
        Assert.Equal(space, begin.Space);
        Assert.Equal(2, begin.Entities.Count);

        // 届いた順に GizmoSession へ通す。
        gizmoSession.OnBegin(begin);
        foreach (var update in client.Events<GizmoUpdate>(GizmoUpdate.MessageType))
        {
            gizmoSession.OnUpdate(update);
        }
        gizmoSession.OnEnd(end);

        Assert.Equal(1, stack.UndoCount);
        var expectedDelta = (float)(HitX(endX, startY, center) - HitX(startX, startY, center));
        Assert.True(MathF.Abs(expectedDelta) > 0.1f, $"動かす量が小さすぎる: {expectedDelta}");
        foreach (var (id, start) in new[] { (cubeA, startA), (cubeB, startB) })
        {
            var actual = Position(scene, id);
            Assert.True(
                Math.Abs(actual.X - (start.X + expectedDelta)) <= Tolerance,
                $"{id} の X: 期待 {start.X + expectedDelta}、実際 {actual.X}");
            Assert.Equal(start.Y, actual.Y, 5);
            Assert.Equal(start.Z, actual.Z, 5);
        }

        // Undo で開始の位置に戻る。
        stack.Undo();
        Assert.Equal(startA, Position(scene, cubeA));
        Assert.Equal(startB, Position(scene, cubeB));

        // Debug Layer が有効で、エラーが 0。
        var statsBefore = client.Events<Stats>(Stats.MessageType).Count;
        var statsDeadline = DateTime.UtcNow + s_wait;
        while (client.Events<Stats>(Stats.MessageType).Count == statsBefore)
        {
            Assert.True(DateTime.UtcNow < statsDeadline, "ドラッグのあとの Stats が届かなかった");
            await Task.Delay(50);
        }

        Assert.All(client.Events<Stats>(Stats.MessageType).Skip(statsBefore), s =>
        {
            Assert.True(s.DebugLayerEnabled);
            Assert.Equal(0, s.DebugLayerErrorCount);
        });
    }
}
