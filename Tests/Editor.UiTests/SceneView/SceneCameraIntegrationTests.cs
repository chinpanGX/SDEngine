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

// FR-SV-03 の受け入れ条件 1〜3（L2-i。D-TST-09、D-TST-10）。実際の Runtime.exe を --null-render --test-mode で起動する。GPU もデスクトップも要らない。
// 入力は InjectInput（Win32 の入力と同じ InputQueue に入る）、カメラは QueryViewCamera で読み、期待値はテストの中の CPU の式で出す（1e-4 以内）。
// カメラ操作の定数（SceneCameraSettings の暫定値。最後の人の確認で決める。D-PH-23）は、ランタイムの既定値と同じ値をここにも書く。
public sealed class SceneCameraIntegrationTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    private const float Tolerance = 1e-4f;
    private const float DegreesPerPixel = 0.25f;
    private const float PanPerPixelPerDistance = 0.0015f;
    private const float ZoomFactorPerNotch = 0.85f;
    private const float SpeedFactorPerNotch = 1.25f;

    private sealed class Rig : IDisposable
    {
        private readonly RuntimeConnectionManager _manager;
        private readonly RuntimeQueryClient _client;

        public Rig(params string[] extraArguments)
        {
            _manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render", .. extraArguments]);
            _client = new RuntimeQueryClient(_manager.Channel);
            Client = _client;
            Manager = _manager;
        }

        public RuntimeConnectionManager Manager { get; }

        public RuntimeQueryClient Client { get; }

        public static async Task<Rig> StartAsync(params string[] extraArguments)
        {
            var rig = new Rig(extraArguments);
            rig.Manager.Start();
            await rig.Manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
            return rig;
        }

        public void Inject(params InputEventMessage[] events)
        {
            Client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput { Events = events });
        }

        public Task<QueryViewCameraResult> QueryAsync()
        {
            return Client.AskAsync<QueryViewCamera, QueryViewCameraResult>(QueryViewCamera.MessageType, new QueryViewCamera());
        }

        /// <summary>注視点 (0, 0, 0)、ヨー 0、ピッチ 0、距離 10（位置は (0, 0, -10)）、速度 <paramref name="speed"/> に戻す。</summary>
        public async Task ResetCameraAsync(float speed = 2f)
        {
            Client.Send(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
            {
                Position = ViewCameraState.WriteVector3(new Vector3(0, 0, -10)),
                Rotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
                Speed = speed,
                Distance = 10f,
            });
            var camera = await QueryAsync();
            Assert.Equal(speed, camera.Speed, Tolerance);
        }

        public void Dispose()
        {
            _client.Dispose();
            _manager.Dispose();
        }
    }

    private static InputEventMessage Key(InputEventKind kind, char key) => new() { Kind = kind, Key = key };

    private static InputEventMessage Mouse(InputEventKind kind, InputMouseButton button, float x, float y, bool alt = false) =>
        new() { Kind = kind, Button = button, X = x, Y = y, Alt = alt };

    private static InputEventMessage Advance(float seconds) => new() { Kind = InputEventKind.Advance, Seconds = seconds };

    // ---- 参照の式（ランタイムの関数は呼ばない）----

    private static Vector3 Forward(float yawDegrees, float pitchDegrees)
    {
        var yaw = yawDegrees * MathF.PI / 180f;
        var pitch = pitchDegrees * MathF.PI / 180f;
        return new Vector3(MathF.Cos(pitch) * MathF.Sin(yaw), MathF.Sin(pitch), MathF.Cos(pitch) * MathF.Cos(yaw));
    }

    private static Vector3 Right(float yawDegrees)
    {
        var yaw = yawDegrees * MathF.PI / 180f;
        return new Vector3(MathF.Cos(yaw), 0, -MathF.Sin(yaw));
    }

    /// <summary>クォータニオンが表す向きの、右（+X を回した向き）と前方（+Z を回した向き）。回転の行列の 1 行目と 3 行目。</summary>
    private static (Vector3 Right, Vector3 Forward) Axes(Quaternion q)
    {
        var right = new Vector3(1 - (2 * ((q.Y * q.Y) + (q.Z * q.Z))), 2 * ((q.X * q.Y) + (q.Z * q.W)), 2 * ((q.X * q.Z) - (q.Y * q.W)));
        var forward = new Vector3(2 * ((q.X * q.Z) + (q.Y * q.W)), 2 * ((q.Y * q.Z) - (q.X * q.W)), 1 - (2 * ((q.X * q.X) + (q.Y * q.Y))));
        return (right, forward);
    }

    private static void AssertNear(Vector3 expected, Vector3? actual, string what)
    {
        Assert.NotNull(actual);
        Assert.True(Vector3.Distance(expected, actual.Value) <= Tolerance, $"{what}: 期待 {expected}、実際 {actual}");
    }

    private static void AssertPose(QueryViewCameraResult camera, Vector3 expectedPosition, float expectedYaw, float expectedPitch)
    {
        AssertNear(expectedPosition, ViewCameraState.ReadVector3(camera.Position), "位置");
        var rotation = ViewCameraState.ReadQuaternion(camera.Rotation);
        Assert.NotNull(rotation);
        var (right, forward) = Axes(rotation.Value);
        AssertNear(Forward(expectedYaw, expectedPitch), forward, "前方");
        AssertNear(Right(expectedYaw), right, "右");
    }

    [Fact]
    public async Task RightDrag_LooksAround_AndWasd_MovesAlongTheView()
    {
        using var rig = await Rig.StartAsync("--test-mode");
        await rig.ResetCameraAsync(speed: 2f);

        // 右へ 40 画素、上へ 40 画素: ヨー +10 度、ピッチ +10 度。位置は変わらない。
        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Right, 100, 100),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Right, 140, 60));
        AssertPose(await rig.QueryAsync(), new Vector3(0, 0, -10), 40 * DegreesPerPixel, 40 * DegreesPerPixel);

        // W を 1 秒（速度 2）: 前方へ 2 m。
        rig.Inject(Key(InputEventKind.KeyDown, 'W'), Advance(1f), Key(InputEventKind.KeyUp, 'W'));
        var yaw = 40 * DegreesPerPixel;
        var pitch = 40 * DegreesPerPixel;
        var afterW = new Vector3(0, 0, -10) + (Forward(yaw, pitch) * 2f);
        AssertPose(await rig.QueryAsync(), afterW, yaw, pitch);

        // D を 0.5 秒: 右へ 1 m。E を 0.5 秒: 世界の上へ 1 m。S と A と Q を 0.5 秒: 後ろ、左、下へ 1 m ずつ。
        rig.Inject(Key(InputEventKind.KeyDown, 'D'), Advance(0.5f), Key(InputEventKind.KeyUp, 'D'));
        var afterD = afterW + Right(yaw);
        AssertPose(await rig.QueryAsync(), afterD, yaw, pitch);
        rig.Inject(Key(InputEventKind.KeyDown, 'E'), Advance(0.5f), Key(InputEventKind.KeyUp, 'E'));
        var afterE = afterD + new Vector3(0, 1, 0);
        AssertPose(await rig.QueryAsync(), afterE, yaw, pitch);
        rig.Inject(
            Key(InputEventKind.KeyDown, 'S'), Key(InputEventKind.KeyDown, 'A'), Key(InputEventKind.KeyDown, 'Q'), Advance(0.5f),
            Key(InputEventKind.KeyUp, 'S'), Key(InputEventKind.KeyUp, 'A'), Key(InputEventKind.KeyUp, 'Q'));
        var afterBack = afterE - Forward(yaw, pitch) - Right(yaw) - new Vector3(0, 1, 0);
        AssertPose(await rig.QueryAsync(), afterBack, yaw, pitch);

        // 右ボタンを離したら、キーを押していても動かない。
        rig.Inject(Mouse(InputEventKind.MouseUp, InputMouseButton.Right, 140, 60), Key(InputEventKind.KeyDown, 'W'), Advance(1f));
        AssertPose(await rig.QueryAsync(), afterBack, yaw, pitch);
    }

    [Fact]
    public async Task AltLeftDrag_OrbitsAroundThePivot()
    {
        using var rig = await Rig.StartAsync("--test-mode");
        await rig.ResetCameraAsync();

        // 右へ 40 画素、下へ 20 画素: ヨー +10 度、ピッチ -5 度。注視点 (0, 0, 0) の周りを、距離 10 のまま回る。
        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Left, 100, 100, alt: true),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Left, 140, 120, alt: true));

        var camera = await rig.QueryAsync();
        var yaw = 40 * DegreesPerPixel;
        var pitch = -20 * DegreesPerPixel;
        AssertPose(camera, -Forward(yaw, pitch) * 10f, yaw, pitch);
        AssertNear(Vector3.Zero, ViewCameraState.ReadVector3(camera.Pivot), "注視点");
        Assert.Equal(10f, camera.Distance, Tolerance);

        // Alt の無い左ドラッグは、何もしない。
        rig.Inject(
            Mouse(InputEventKind.MouseUp, InputMouseButton.Left, 140, 120),
            Mouse(InputEventKind.MouseDown, InputMouseButton.Left, 0, 0),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Left, 90, 90));
        AssertPose(await rig.QueryAsync(), -Forward(yaw, pitch) * 10f, yaw, pitch);
    }

    [Fact]
    public async Task MiddleDrag_Pans_AndTheWheel_Zooms()
    {
        using var rig = await Rig.StartAsync("--test-mode");
        await rig.ResetCameraAsync();

        // 右へ 50 画素、下へ 20 画素: 景色がドラッグに付いてくるので、カメラは左（-X）と上（+Y）へ動く。
        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Middle, 100, 100),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Middle, 150, 120),
            Mouse(InputEventKind.MouseUp, InputMouseButton.Middle, 150, 120));
        var scale = PanPerPixelPerDistance * 10f;
        var pivot = new Vector3(-50 * scale, 20 * scale, 0);
        var camera = await rig.QueryAsync();
        AssertPose(camera, pivot + new Vector3(0, 0, -10), 0, 0);
        AssertNear(pivot, ViewCameraState.ReadVector3(camera.Pivot), "注視点");

        // ホイール 3 目盛り（奥へ）: 注視点へ寄る。距離は 0.85 の 3 乗倍。
        rig.Inject(new InputEventMessage { Kind = InputEventKind.MouseWheel, Wheel = 3f });
        var distance = 10f * MathF.Pow(ZoomFactorPerNotch, 3);
        camera = await rig.QueryAsync();
        AssertPose(camera, pivot + new Vector3(0, 0, -distance), 0, 0);
        Assert.Equal(distance, camera.Distance, Tolerance);
    }

    [Fact]
    public async Task TheWheelDuringARightDrag_ChangesTheSpeed()
    {
        using var rig = await Rig.StartAsync("--test-mode");
        await rig.ResetCameraAsync(speed: 2f);

        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Right, 0, 0),
            new InputEventMessage { Kind = InputEventKind.MouseWheel, Wheel = 2f });

        var camera = await rig.QueryAsync();
        Assert.Equal(2f * MathF.Pow(SpeedFactorPerNotch, 2), camera.Speed, Tolerance);
        // 距離（ズーム）は変わらない。
        Assert.Equal(10f, camera.Distance, Tolerance);
    }

    [Fact]
    public async Task TheCameraSpeedFromSetViewOptions_ScalesTheMovementProportionally()
    {
        using var rig = await Rig.StartAsync("--test-mode");
        var moved = new List<float>();

        foreach (var speed in new[] { 1f, 2f, 4f })
        {
            await rig.ResetCameraAsync();
            rig.Client.Send(EnvelopeKind.Command, SetViewOptions.MessageType, new SetViewOptions { CameraSpeed = speed });
            rig.Inject(
                Mouse(InputEventKind.MouseDown, InputMouseButton.Right, 0, 0),
                Key(InputEventKind.KeyDown, 'W'), Advance(1f), Key(InputEventKind.KeyUp, 'W'),
                Mouse(InputEventKind.MouseUp, InputMouseButton.Right, 0, 0));
            var camera = await rig.QueryAsync();
            Assert.Equal(speed, camera.Speed, Tolerance);
            moved.Add(ViewCameraState.ReadVector3(camera.Position)!.Value.Z - -10f);
        }

        Assert.Equal(1f, moved[0], Tolerance);
        Assert.Equal(2f * moved[0], moved[1], Tolerance);
        Assert.Equal(4f * moved[0], moved[2], Tolerance);
    }

    [Fact]
    public async Task SetViewCamera_RestoresWhatQueryViewCameraReported_IncludingThePivotAndDistance()
    {
        using var rig = await Rig.StartAsync("--test-mode");
        // カメラを動かして（Alt+左ドラッグでヨー 30 度、ピッチ -20 度。中ボタンでパン。速度 9）、その値を読む。
        await rig.ResetCameraAsync();
        rig.Client.Send(EnvelopeKind.Command, SetViewOptions.MessageType, new SetViewOptions { CameraSpeed = 9f });
        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Left, 0, 0, alt: true),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Left, 120, 80, alt: true),
            Mouse(InputEventKind.MouseUp, InputMouseButton.Left, 120, 80),
            Mouse(InputEventKind.MouseDown, InputMouseButton.Middle, 0, 0),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Middle, 100, 40),
            Mouse(InputEventKind.MouseUp, InputMouseButton.Middle, 100, 40));
        var saved = await rig.QueryAsync();
        var yaw = 120 * DegreesPerPixel;
        var pitch = -80 * DegreesPerPixel;
        Assert.Equal(30f, yaw, Tolerance);
        Assert.Equal(-20f, pitch, Tolerance);
        Assert.Equal(9f, saved.Speed, Tolerance);

        // ランタイムを起動し直した（カメラが既定に戻った）ことにして、エディタが送り直す。
        await rig.ResetCameraAsync(speed: 3f);
        rig.Client.Send(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
        {
            Position = saved.Position?.DeepClone(),
            Rotation = saved.Rotation?.DeepClone(),
            Speed = saved.Speed,
            Distance = saved.Distance,
        });
        var restored = await rig.QueryAsync();

        AssertPose(restored, ViewCameraState.ReadVector3(saved.Position)!.Value, yaw, pitch);
        AssertNear(ViewCameraState.ReadVector3(saved.Pivot)!.Value, ViewCameraState.ReadVector3(restored.Pivot), "注視点");
        Assert.Equal(saved.Distance, restored.Distance, Tolerance);
        Assert.Equal(saved.Speed, restored.Speed, Tolerance);

        // 戻したあとの Alt+左ドラッグの回転の中心は、同じ注視点。
        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Left, 0, 0, alt: true),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Left, 80, 0, alt: true));
        var orbited = await rig.QueryAsync();
        var newYaw = yaw + (80 * DegreesPerPixel);
        var pivot = ViewCameraState.ReadVector3(saved.Pivot)!.Value;
        AssertPose(orbited, pivot - (Forward(newYaw, pitch) * saved.Distance), newYaw, pitch);
    }

    [Fact]
    public async Task WithoutTestMode_InjectInputIsRefused()
    {
        using var rig = await Rig.StartAsync();
        var before = await rig.QueryAsync();

        rig.Inject(
            Mouse(InputEventKind.MouseDown, InputMouseButton.Right, 0, 0),
            Mouse(InputEventKind.MouseMove, InputMouseButton.Right, 200, 0));

        var after = await rig.QueryAsync();
        Assert.Equal(before.Yaw, after.Yaw, Tolerance);
        Assert.Equal(before.Pitch, after.Pitch, Tolerance);
    }

    [Fact]
    public async Task F_ReturnsAShortcut_AndFocusSelectionMovesThePivotToTheCenterOfTheSelectionBox()
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scene = new SceneDocument();
        // メッシュの無いエンティティ (2, 3, 4)（箱は 1 m の立方体 [1.5..2.5]、[2.5..3.5]、[3.5..4.5]）。
        var emptyTransform = ComponentData.CreateDefault(schema, "Transform");
        emptyTransform.Set("localPosition", new JsonArray(2f, 3f, 4f));
        var emptyId = EntityId.NewId();
        scene.CreateEntity(emptyId, null, 0, [ComponentData.CreateDefault(schema, "EntityInfo"), emptyTransform]);
        // 内蔵の Cube（メッシュの箱は半辺 0.5。原点）。
        var menu = new CreateMenuViewModel(scene, new SelectionService(), new UndoStack(), schema);
        var cubeId = menu.Create(EntityTemplates.Get("Cube"), null);

        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render", "--test-mode"]);
        using var session = new SyncSession(manager.Channel, scene, schema, null, TimeProvider.System, new SyncSessionOptions());
        manager.AttachSync(session);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

        async Task<QueryViewCameraResult> FocusAsync(params EntityId[] ids)
        {
            client.Send(EnvelopeKind.Command, SetSelection.MessageType, new SetSelection { Ids = [.. ids.Select(id => id.ToString())], Primary = ids[0].ToString() });
            // F を送ると、ランタイムが Shortcut{F} を返す。それを受けて FocusSelection を送る。
            var before = client.Events<Shortcut>(Shortcut.MessageType).Count;
            client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput { Events = [Key(InputEventKind.KeyDown, 'F')] });
            var deadline = DateTime.UtcNow + s_wait;
            while (client.Events<Shortcut>(Shortcut.MessageType).Count == before)
            {
                Assert.True(DateTime.UtcNow < deadline, "Shortcut{F} が届かなかった");
                await Task.Delay(20);
            }
            Assert.Equal("F", client.Events<Shortcut>(Shortcut.MessageType)[^1].Chord);
            client.Send(EnvelopeKind.Command, FocusSelection.MessageType, new FocusSelection());
            return await client.AskAsync<QueryViewCamera, QueryViewCameraResult>(QueryViewCamera.MessageType, new QueryViewCamera());
        }

        // メッシュの無いエンティティだけ: 中心は (2, 3, 4)。
        var camera = await FocusAsync(emptyId);
        AssertNear(new Vector3(2, 3, 4), ViewCameraState.ReadVector3(camera.Pivot), "メッシュの無い選択の注視点");

        // Cube だけ（メッシュの箱 [-0.5..0.5]）: 中心は原点。
        camera = await FocusAsync(cubeId);
        AssertNear(Vector3.Zero, ViewCameraState.ReadVector3(camera.Pivot), "Cube の注視点");

        // 両方: 箱を合わせた [-0.5..2.5]、[-0.5..3.5]、[-0.5..4.5] の中心 (1, 1.5, 2)。
        camera = await FocusAsync(emptyId, cubeId);
        AssertNear(new Vector3(1, 1.5f, 2), ViewCameraState.ReadVector3(camera.Pivot), "合わせた箱の注視点");
    }
}
