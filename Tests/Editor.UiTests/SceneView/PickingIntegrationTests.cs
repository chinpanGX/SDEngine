using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// FR-SV-04 の受け入れ条件 1（L2。GPU と Debug Layer を有効にした本物の Runtime.exe。D-TST-10）。
// Cube 2 つと Light 1 つを置き、カメラを固定して、それぞれが写る画素を InjectInput の左クリック（Ctrl あり / なし）で押し、
// 届いた Picked の guid、ctrl、shift を確かめる。実際のマウスは使わない。PickAt でも同じ GUID が返ることを確かめる。
public sealed class PickingIntegrationTests
{
    private const int Width = 800;
    private const int Height = 600;

    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(60);
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    // カメラは (0, 0, -10) から +Z を見る（縦の画角 60 度、800 x 600）。z = 0 の面の半分の高さは 10 * tan(30 度)。
    private static (float X, float Y) PixelOf(float worldX, float worldY)
    {
        var halfHeight = 10f * MathF.Tan(MathF.PI / 6f);
        var halfWidth = halfHeight * Width / Height;
        return ((Width / 2f) + (worldX / halfWidth * (Width / 2f)), (Height / 2f) - (worldY / halfHeight * (Height / 2f)));
    }

    private static InputEventMessage Mouse(InputEventKind kind, float x, float y, bool ctrl, bool shift) =>
        new() { Kind = kind, Button = InputMouseButton.Left, X = x, Y = y, Ctrl = ctrl, Shift = shift };

    [GpuDesktopFact]
    public async Task ClickingPixels_PicksTheExpectedEntities_WithTheModifiers()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        var menu = new CreateMenuViewModel(scene, new SelectionService(), new UndoStack(), schema);
        var cubeA = menu.Create(EntityTemplates.Get("Cube"), null);
        var cubeB = menu.Create(EntityTemplates.Get("Cube"), null);
        var light = menu.Create(EntityTemplates.Get("PointLight"), null);
        SetPosition(scene, cubeA, 0, 0, 0);
        SetPosition(scene, cubeB, 2, 0, 0);
        SetPosition(scene, light, -3, 2, 0);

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
            Position = ViewCameraState.WriteVector3(new Vector3(0, 0, -10)),
            Rotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
            Speed = 2f,
            Distance = 10f,
        });

        var cubeAPixel = PixelOf(0, 0);
        var cubeBPixel = PixelOf(2, 0);
        var lightPixel = PixelOf(-3, 2);
        var emptyPixel = PixelOf(5.5f, -3.5f);

        // シーンが届いて描かれるまで、PickAt で待つ。
        await WaitForPickAsync(client, cubeAPixel, cubeA.ToString());

        // PickAt も同じ GUID を返す。何も無い画素は当たらない。
        Assert.Equal(cubeB.ToString(), (await PickAtAsync(client, cubeBPixel)).Guid);
        Assert.Equal(light.ToString(), (await PickAtAsync(client, lightPixel)).Guid);
        var nothing = await PickAtAsync(client, emptyPixel);
        Assert.False(nothing.Hit);

        // クリック（InjectInput）。Ctrl なし、Ctrl あり、Shift あり、何も無い画素。
        var clicks = new (float X, float Y)[] { cubeAPixel, cubeBPixel, lightPixel, cubeAPixel, emptyPixel };
        var modifiers = new (bool Ctrl, bool Shift)[] { (false, false), (true, false), (false, true), (false, false), (false, false) };
        var expected = new[] { cubeA.ToString(), cubeB.ToString(), light.ToString(), cubeA.ToString(), "" };
        for (var i = 0; i < clicks.Length; i++)
        {
            var before = client.Events<Picked>(Picked.MessageType).Count;
            var (x, y) = clicks[i];
            var (ctrl, shift) = modifiers[i];
            client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput { Events = [
                Mouse(InputEventKind.MouseDown, x, y, ctrl, shift),
                Mouse(InputEventKind.MouseUp, x, y, ctrl, shift)] });
            var deadline = DateTime.UtcNow + s_wait;
            while (client.Events<Picked>(Picked.MessageType).Count == before)
            {
                Assert.True(DateTime.UtcNow < deadline, $"{i} 番目のクリックの Picked が届かなかった");
                await Task.Delay(20);
            }

            var picked = client.Events<Picked>(Picked.MessageType)[before];
            Assert.Equal(expected[i], picked.Guid);
            Assert.Equal(ctrl, picked.Ctrl);
            Assert.Equal(shift, picked.Shift);
        }

        // Debug Layer のエラーが 0。
        await Task.Delay(500);
        var stats = client.Events<Stats>(Stats.MessageType);
        Assert.All(stats, s => Assert.Equal(0, s.DebugLayerErrorCount));
    }

    private static void SetPosition(SceneDocument scene, EntityId id, float x, float y, float z)
    {
        scene.SetFields(id, "Transform", [("localPosition", new JsonArray(x, y, z))]);
    }

    private static async Task<PickAtResult> PickAtAsync(RuntimeQueryClient client, (float X, float Y) pixel)
    {
        return await client.AskAsync<PickAt, PickAtResult>(PickAt.MessageType, new PickAt
        {
            ViewId = 0,
            X = (int)pixel.X,
            Y = (int)pixel.Y,
            Mode = PickMode.Entity,
        });
    }

    private static async Task WaitForPickAsync(RuntimeQueryClient client, (float X, float Y) pixel, string guid)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (true)
        {
            var result = await PickAtAsync(client, pixel);
            if (result.Guid == guid)
            {
                return;
            }
            Assert.True(DateTime.UtcNow < deadline, "シーンの Cube が ID バッファに写らなかった");
            await Task.Delay(100);
        }
    }

}
