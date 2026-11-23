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

// FR-SV-05 の受け入れ条件 2（L2。UI 自動化）: QueryGizmo の X 軸の画面位置から、Scene View の子ウィンドウへマウスのメッセージ
// （WM_MOUSEMOVE、WM_LBUTTONDOWN、WM_LBUTTONUP）を直接送ってドラッグし（実際のカーソルとフォーカスは動かさない）、X が動き、Y と Z の変化が 1e-3 以下であることを確かめる。
// QueryGizmo は、エディタの代わりのクライアント（RuntimeQueryClient）から、ランタイムへ問い合わせる。
public sealed class GizmoUiTests
{
    private const int Width = 800;
    private const int Height = 600;
    private const float CameraZ = -10f;
    private const uint WmMouseMove = 0x0200;
    private const uint WmLButtonDown = 0x0201;
    private const uint WmLButtonUp = 0x0202;
    private const uint MkLButton = 0x0001;

    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(60);
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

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

    [GpuDesktopFact]
    public async Task DraggingTheXAxisWithMouseMessages_MovesOnlyAlongX()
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
        client.Send(EnvelopeKind.Command, SetTool.MessageType, new SetTool { Tool = GizmoTool.Move, Pivot = GizmoPivot.Pivot, Space = GizmoSpace.Global });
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
        var startX = (int)MathF.Round(axisX);
        var startY = (int)MathF.Round(axisY);

        var child = NativeWindows.FindChild(parent.Handle, "SDEngine.Window");
        Assert.NotEqual(IntPtr.Zero, child);

        var stack = new UndoStack();
        using var gizmoSession = new GizmoSession(scene, stack, session);
        var startA = Position(scene, cubeA);
        var startB = Position(scene, cubeB);

        // ドラッグ: 軸の上へ動かし、押し、動かし、離す。ImGui が位置とボタンを別のフレームで受けるので、メッセージの間を空ける。
        async Task Post(uint message, int x, uint keys)
        {
            NativeWindows.PostMouse(child, message, x, startY, keys);
            await Task.Delay(80);
        }

        await Post(WmMouseMove, startX, 0);
        await Post(WmLButtonDown, startX, MkLButton);
        for (var step = 1; step <= 4; step++)
        {
            await Post(WmMouseMove, startX + (15 * step), MkLButton);
        }
        await Post(WmLButtonUp, startX + 60, 0);

        var end = await client.WaitForEventAsync<GizmoEnd>(GizmoEnd.MessageType, _ => true, s_wait);
        var begin = Assert.Single(client.Events<GizmoBegin>(GizmoBegin.MessageType));
        gizmoSession.OnBegin(begin);
        foreach (var update in client.Events<GizmoUpdate>(GizmoUpdate.MessageType))
        {
            gizmoSession.OnUpdate(update);
        }
        gizmoSession.OnEnd(end);

        Assert.Equal(1, stack.UndoCount);
        foreach (var (id, start) in new[] { (cubeA, startA), (cubeB, startB) })
        {
            var actual = Position(scene, id);
            Assert.True(actual.X - start.X > 0.1f, $"{id} の X が動かなかった: {start.X} -> {actual.X}");
            Assert.True(Math.Abs(actual.Y - start.Y) <= 1e-3, $"{id} の Y が変わった: {start.Y} -> {actual.Y}");
            Assert.True(Math.Abs(actual.Z - start.Z) <= 1e-3, $"{id} の Z が変わった: {start.Z} -> {actual.Z}");
        }
    }
}
