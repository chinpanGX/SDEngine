using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Game View の絵が、パネルより小さく、余白を付けて出ているときも、マウスの位置にある UI を正しく選ぶ（L2。本物の Runtime.exe）。
// UI がホイールを隠したかは、デモのスクリプトの Orbit Camera がホイールで変える距離で読む。1 回のホイールで、距離に 0.9 を掛ける。
// 入力は InjectInput で送る（実際のマウスは使わない）。GPU が無い環境では、理由付きで SKIP になる。
public sealed class UiPointerIntegrationTests
{
    private const int GameViewId = 1;
    private const int PanelWidth = 800;
    private const int PanelHeight = 600;
    private const double Tolerance = 0.001;
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(60);
    // 2 つの入力を、別のフレームで受けさせる間。
    private static readonly TimeSpan s_betweenInputs = TimeSpan.FromMilliseconds(300);
    private static readonly EntityId s_target = EntityId.Parse("36100000000000000000000000000001");
    private static readonly EntityId s_camera = EntityId.Parse("36100000000000000000000000000002");
    private static readonly EntityId s_canvas = EntityId.Parse("36100000000000000000000000000003");
    private static readonly EntityId s_image = EntityId.Parse("36100000000000000000000000000004");

    [GpuDesktopFact]
    public async Task GameViewInput_UsesTheDisplayedRect()
    {
        var schema = SchemaDocument.Load(
            Path.Combine(BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json"), BuildOutput.DemoProject);
        var scene = BuildScene(schema);

        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", "--test-mode"]);
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System);
        manager.AttachSync(session);
        using var router = new RuntimeEventRouter(session);
        using var client = new RuntimeQueryClient(session);
        var playback = new PlaybackViewModel(session);
        playback.Attach(router);
        playback.AttachSync(session);

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
        {
            ViewId = GameViewId,
            ParentHwnd = parent.Handle.ToInt64(),
            Width = PanelWidth,
            Height = PanelHeight,
            Dpi = 96,
            Kind = "game",
        });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, ready => ready.ViewId == GameViewId, s_wait);
        // 1280 × 720 の絵は、800 × 600 のパネルの (0, 75, 800, 450) に出る。
        client.Send(EnvelopeKind.Command, SetViewOptions.MessageType, new SetViewOptions
        {
            ViewId = GameViewId,
            Resolution = new ViewResolution { Width = 1280, Height = 720 },
        });

        playback.PlayCommand.Execute(null);
        // カメラは中心から 4 離して置いた。スクリプトが動くと、既定の 5 から 4 になる。
        await WaitForRadiusAsync(client, 4.0, "再生して、Orbit Camera が動く");

        // 子ウィンドウの中心は Image の外。
        NativeWindows.PostLeftClickAtCenter(NativeWindows.FindChild(parent.Handle, SceneViewElements.ChildWindowClass));
        await client.WaitForEventAsync<ViewFocus>(ViewFocus.MessageType, focus => focus.Focused, s_wait);

        // 絵の (320, 539.2)。Image の中なので、ホイールは隠れる。範囲を渡していなければ、Image の外になって 3.6 になる。
        Inject(client, 200f, 412f, 1f);
        await Task.Delay(s_betweenInputs);
        Assert.Equal(4.0, await ReadRadiusAsync(client), Tolerance);

        // 絵の (512, 744)。余白なので、ホイールは見える。範囲を渡していなければ、Image の中になって変わらない。
        Inject(client, 320f, 540f, 2f);
        await WaitForRadiusAsync(client, 3.24, "余白でのホイールが、スクリプトに届く");
    }

    private static SceneDocument BuildScene(SchemaDocument schema)
    {
        var scene = new SceneDocument();
        scene.CreateEntity(s_target, null, 0, [Info(schema, "Target"), Transform(schema, 0.0)]);

        var script = ComponentData.CreateDefault(schema, "OrbitCamera");
        script.Set("target", new JsonObject { ["entity"] = s_target.ToString() });
        scene.CreateEntity(s_camera, null, 1,
        [
            Info(schema, "Camera"),
            Transform(schema, -4.0),
            ComponentData.CreateDefault(schema, "VirtualCamera"),
            ComponentData.CreateDefault(schema, "VirtualCameraOrbit"),
            script,
        ]);

        scene.CreateEntity(s_canvas, null, 2, [Info(schema, "Canvas"), Transform(schema, 0.0), ComponentData.CreateDefault(schema, "Canvas")]);
        var rect = ComponentData.CreateDefault(schema, "RectTransform");
        rect.Set("anchorMin", new JsonArray(0.0, 0.0));
        rect.Set("anchorMax", new JsonArray(0.0, 0.0));
        rect.Set("anchoredPosition", new JsonArray(320.0, 180.0));
        rect.Set("sizeDelta", new JsonArray(100.0, 100.0));
        scene.CreateEntity(s_image, s_canvas, 0, [Info(schema, "Image"), Transform(schema, 0.0), rect, ComponentData.CreateDefault(schema, "Image")]);
        return scene;
    }

    private static ComponentData Info(SchemaDocument schema, string name)
    {
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create(name));
        return info;
    }

    private static ComponentData Transform(SchemaDocument schema, double x)
    {
        var transform = ComponentData.CreateDefault(schema, "Transform");
        transform.Set("localPosition", new JsonArray(x, 0.0, 0.0));
        return transform;
    }

    // 移動とホイールを 1 つのメッセージに入れて、同じフレームで受けさせる。
    private static void Inject(RuntimeQueryClient client, float x, float y, float wheel)
    {
        client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput
        {
            ViewId = GameViewId,
            Events =
            [
                new InputEventMessage { Kind = InputEventKind.MouseMove, X = x, Y = y },
                new InputEventMessage { Kind = InputEventKind.MouseWheel, X = x, Y = y, Wheel = wheel },
            ],
        });
    }

    private static async Task<double> ReadRadiusAsync(RuntimeQueryClient client)
    {
        var world = await client.AskAsync<DumpWorld, DumpWorldResult>(DumpWorld.MessageType, new DumpWorld { Guid = s_camera.ToString() });
        var radius = world.Found ? world.Components?["VirtualCameraOrbit"]?["radius"] : null;
        return radius?.GetValue<double>() ?? double.NaN;
    }

    private static async Task WaitForRadiusAsync(RuntimeQueryClient client, double expected, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        var last = double.NaN;
        while (DateTime.UtcNow < deadline)
        {
            last = await ReadRadiusAsync(client);
            if (Math.Abs(last - expected) <= Tolerance)
            {
                return;
            }
            await Task.Delay(50);
        }
        Assert.Fail($"{s_wait.TotalSeconds} 秒以内に、カメラの radius が {expected} にならなかった: {what}（最後の値: {last}）");
    }
}
