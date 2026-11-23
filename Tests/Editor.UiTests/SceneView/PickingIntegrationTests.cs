using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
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
    private static readonly TimeSpan s_pickAtWithin = TimeSpan.FromSeconds(1);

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
        // Tests/Scenes/picking_basic.scene（D-ENG-59）: Cube 2 つ（(0, 0, 0)、(2, 0, 0)）と Point Light（(-3, 2, 0)）。固定の GUID。
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Tests", "Scenes", "picking_basic.scene")), schema));
        var cubeA = EntityId.Parse("a8000000000000000000000000000001");
        var cubeB = EntityId.Parse("a8000000000000000000000000000002");
        var light = EntityId.Parse("a8000000000000000000000000000003");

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
        var expected = new string?[] { cubeA.ToString(), cubeB.ToString(), light.ToString(), cubeA.ToString(), null };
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
            // 何も無い画素は、空の文字列ではなく JSON の null。
            Assert.Equal(expected[i], picked.Guid?.GetValue<string>());
            Assert.Equal(ctrl, picked.Ctrl);
            Assert.Equal(shift, picked.Shift);
        }

        // Debug Layer が有効で、エラーが 0。最後のクリックのあとに届いた Stats で確かめる（届かなければ失敗）。
        // Stats の DebugLayerErrorCount は、エラー（警告は含まない）の数。
        var statsBefore = client.Events<Stats>(Stats.MessageType).Count;
        var statsDeadline = DateTime.UtcNow + s_wait;
        while (client.Events<Stats>(Stats.MessageType).Count == statsBefore)
        {
            Assert.True(DateTime.UtcNow < statsDeadline, "最後のクリックのあとの Stats が届かなかった");
            await Task.Delay(50);
        }

        var lastStats = client.Events<Stats>(Stats.MessageType).Skip(statsBefore);
        Assert.All(lastStats, s =>
        {
            Assert.True(s.DebugLayerEnabled);
            Assert.Equal(0, s.DebugLayerErrorCount);
        });
    }

    // メッシュが 0 件（ライトだけ）のシーンでも、アイコンを選べ、背景のクリックで選択を解除できる（描くメッシュが無いと
    // ID バッファを描かず、クリックが捨てられた不具合の再現）。
    [GpuDesktopFact]
    public async Task LightOnlyScene_PicksTheIcon_AndTheBackgroundIsNull()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Tests", "Scenes", "picking_light_only.scene")), schema));
        var light = EntityId.Parse("a8000000000000000000000000000011");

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

        var lightPixel = PixelOf(-3, 2);
        var emptyPixel = PixelOf(5.5f, -3.5f);
        await WaitForPickAsync(client, lightPixel, light.ToString());
        Assert.False((await PickAtAsync(client, emptyPixel)).Hit);

        foreach (var (pixel, expected) in new[] { (lightPixel, light.ToString()), (emptyPixel, (string?)null) })
        {
            var before = client.Events<Picked>(Picked.MessageType).Count;
            client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput { Events = [
                Mouse(InputEventKind.MouseDown, pixel.X, pixel.Y, false, false),
                Mouse(InputEventKind.MouseUp, pixel.X, pixel.Y, false, false)] });
            var deadline = DateTime.UtcNow + s_wait;
            while (client.Events<Picked>(Picked.MessageType).Count == before)
            {
                Assert.True(DateTime.UtcNow < deadline, "ライトだけのシーンで、クリックの Picked が届かなかった");
                await Task.Delay(20);
            }

            Assert.Equal(expected, client.Events<Picked>(Picked.MessageType)[before].Guid?.GetValue<string>());
        }
    }

    // PickAt の応答の期限は 1 秒（21_通信と同期 §3.4）。準備を待つあいだは、WaitForPickAsync が長い期限で呼ぶ。
    private static async Task<PickAtResult> PickAtAsync(RuntimeQueryClient client, (float X, float Y) pixel, TimeSpan? timeout = null)
    {
        return await client.AskAsync<PickAt, PickAtResult>(PickAt.MessageType, new PickAt
        {
            ViewId = 0,
            X = (int)pixel.X,
            Y = (int)pixel.Y,
            Mode = PickMode.Entity,
        }, timeout ?? s_pickAtWithin);
    }

    private static async Task WaitForPickAsync(RuntimeQueryClient client, (float X, float Y) pixel, string guid)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (true)
        {
            var result = await PickAtAsync(client, pixel, s_wait);
            if (result.Guid == guid)
            {
                return;
            }
            Assert.True(DateTime.UtcNow < deadline, "シーンの Cube が ID バッファに写らなかった");
            await Task.Delay(100);
        }
    }
}
