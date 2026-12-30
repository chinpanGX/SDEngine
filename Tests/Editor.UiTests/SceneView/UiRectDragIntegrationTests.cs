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

// Scene View で UI の四角をドラッグする（L2。GPU と Debug Layer を有効にした本物の Runtime.exe）。
// Canvas と Image だけのシーンを、板の 1 単位が画面の 1 画素になるカメラで見る。InjectInput（実際のマウスは使わない）で
// 右の辺のつまみを引き、届いた GizmoBegin / GizmoUpdate / GizmoEnd を Editor.Core の GizmoSession に通す。
public sealed class UiRectDragIntegrationTests
{
    private const int Size = 800;
    // 縦の画角 60 度で、高さ 800 の画面の 1 画素が板の 1 単位になる距離（400 / tan 30°）。
    private const float CameraZ = -692.82f;

    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(60);
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);
    private static readonly EntityId s_image = EntityId.Parse("35900000000000000000000000000012");
    private static readonly EntityId s_canvas = EntityId.Parse("35900000000000000000000000000011");

    // Image の中で、つまみと枠から離れた画素。
    private static readonly (int X, int Y) s_insideImage = (450, 420);
    // 右の辺のつまみ。Image は板の x 300〜500、y 350〜450 にある。
    private const float HandleX = 500f;
    private const float HandleY = 400f;
    private const float DragPixels = 40f;

    private sealed class Rig : IDisposable
    {
        private readonly TestParentWindow _parent = TestParentWindow.Create();
        private readonly RuntimeConnectionManager _manager =
            RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--debug-layer", "--test-mode"]);
        private readonly SyncSession _session;
        private readonly SchemaDocument _schema;

        public SceneDocument Scene { get; } = new();
        public RuntimeQueryClient Client { get; }
        public UndoStack Stack { get; } = new();
        public GizmoSession Gizmo { get; }

        public Rig()
        {
            var schema = _schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
            Scene.ReplaceAll(SceneYaml.Read(File.ReadAllText(Path.Combine(
                BuildOutput.RepositoryRoot, "Tests", "Scenes", "ui_rect_drag.scene")), schema));
            _session = new SyncSession(_manager.Channel, Scene, schema, null, TimeProvider.System, new SyncSessionOptions());
            _manager.AttachSync(_session);
            Client = new RuntimeQueryClient(_manager.Channel);
            Gizmo = new GizmoSession(Scene, Stack, _session);
        }

        // Canvas を、画面の UI の板と同じ所に出る World Space の Canvas にする。StartAsync の前に呼ぶ。
        // つまみと画素の位置は、画面の UI のときと同じになる。履歴には積まない。
        public void MakeCanvasWorldSpace()
        {
            Scene.AddComponent(s_canvas, ComponentData.CreateDefault(_schema, RectTransformView.TypeName));
            Scene.SetFields(s_canvas, "Canvas", [("renderMode", JsonValue.Create("WorldSpace"))]);
            Scene.SetFields(s_canvas, RectTransformView.TypeName,
            [
                (RectTransformView.SizeDeltaField, JsonNode.Parse("[800,800]")),
                (RectTransformView.PivotField, JsonNode.Parse("[0.5,0.5]")),
            ]);
            Scene.SetFields(s_canvas, "Transform", [("localPosition", JsonNode.Parse("[400,400,0]"))]);
        }

        public void SetRenderMode(DrawMode draw, DebugViewMode debug) =>
            Client.Send(EnvelopeKind.Command, SetViewOptions.MessageType, new SetViewOptions
            {
                RenderMode = new RenderMode { DrawMode = draw, DebugViewMode = debug },
            });

        // 枠とつまみを入れずに撮った絵の、Image の中の画素 (350, 380) の色。
        public async Task<(byte R, byte G, byte B)> CaptureImagePixelAsync()
        {
            var path = Path.Combine(Path.GetTempPath(), $"sd_ui_world_pick_{Guid.NewGuid():N}.png");
            try
            {
                var result = await Client.AskAsync<CaptureFrame, CaptureFrameResult>(
                    CaptureFrame.MessageType,
                    new CaptureFrame { ViewId = 0, Path = path, EditorOverlay = false, SettleFrames = 18 },
                    s_wait);
                Assert.True(result.Written, result.Error);
                return Pixel(PngDiff.Decode(path), 350, 380);
            }
            finally
            {
                File.Delete(path);
            }
        }

        public async Task StartAsync()
        {
            _manager.Start();
            await _manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
            Client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
            {
                ParentHwnd = _parent.Handle.ToInt64(),
                Width = Size,
                Height = Size,
                Dpi = 96,
            });
            await Client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, s_wait);
            Client.Send(EnvelopeKind.Command, SetViewCamera.MessageType, new SetViewCamera
            {
                Position = ViewCameraState.WriteVector3(new Vector3(400, 400, CameraZ)),
                Rotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
                Speed = 2f,
                Distance = -CameraZ,
            });
            Client.Send(EnvelopeKind.Command, SetTool.MessageType, new SetTool { Tool = GizmoTool.Move });
            Client.Send(EnvelopeKind.Command, SetSelection.MessageType, new SetSelection
            {
                Ids = [s_image.ToString()],
                Primary = s_image.ToString(),
            });
            await WaitForImagePickAsync();
        }

        public async Task<PickAtResult> PickAtAsync() =>
            await Client.AskAsync<PickAt, PickAtResult>(PickAt.MessageType, new PickAt
            {
                ViewId = 0,
                X = s_insideImage.X,
                Y = s_insideImage.Y,
                Mode = PickMode.Entity,
            }, s_wait);

        // つまみを出すあいだ、QueryGizmo の visible は偽のまま。そのため、シーンが届いたことは PickAt で待つ。
        public async Task WaitForImagePickAsync()
        {
            var deadline = DateTime.UtcNow + s_wait;
            while ((await PickAtAsync()).Guid != s_image.ToString())
            {
                Assert.True(DateTime.UtcNow < deadline, "Image が PickAt で返らなかった");
                await Task.Delay(100);
            }
        }

        // 右の辺のつまみを右へ引く。ImGui が位置とボタンを別のフレームで受けるので、メッセージを分けて、間を空ける。
        // 届いたメッセージを GizmoSession に通し、この回の GizmoBegin を返す。
        public async Task<GizmoBegin> DragRightEdgeAsync()
        {
            var beginsBefore = Client.Events<GizmoBegin>(GizmoBegin.MessageType).Count;
            var updatesBefore = Client.Events<GizmoUpdate>(GizmoUpdate.MessageType).Count;
            var endsBefore = Client.Events<GizmoEnd>(GizmoEnd.MessageType).Count;

            await InjectAsync(InputEventKind.MouseMove, HandleX);
            await InjectAsync(InputEventKind.MouseDown, HandleX);
            for (var step = 1; step <= 4; step++)
            {
                await InjectAsync(InputEventKind.MouseMove, HandleX + (DragPixels / 4f * step));
            }
            await InjectAsync(InputEventKind.MouseUp, HandleX + DragPixels);

            var deadline = DateTime.UtcNow + s_wait;
            while (Client.Events<GizmoEnd>(GizmoEnd.MessageType).Count == endsBefore)
            {
                Assert.True(DateTime.UtcNow < deadline, "GizmoEnd が届かなかった");
                await Task.Delay(50);
            }

            var begin = Assert.Single(Client.Events<GizmoBegin>(GizmoBegin.MessageType).Skip(beginsBefore));
            Gizmo.OnBegin(begin);
            foreach (var update in Client.Events<GizmoUpdate>(GizmoUpdate.MessageType).Skip(updatesBefore))
            {
                Gizmo.OnUpdate(update);
            }
            Gizmo.OnEnd(Assert.Single(Client.Events<GizmoEnd>(GizmoEnd.MessageType).Skip(endsBefore)));
            return begin;
        }

        private async Task InjectAsync(InputEventKind kind, float x)
        {
            Client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput
            {
                Events = [new InputEventMessage { Kind = kind, Button = InputMouseButton.Left, X = x, Y = HandleY }],
            });
            await Task.Delay(80);
        }

        public (double X, double Y) Field(string field)
        {
            var values = (JsonArray)Scene.Find(s_image)!.FindComponent(RectTransformView.TypeName)!.Get(field)!;
            return (values[0]!.GetValue<double>(), values[1]!.GetValue<double>());
        }

        // Debug Layer が有効で、エラーが 0。
        public async Task AssertNoDebugLayerErrorsAsync()
        {
            var statsBefore = Client.Events<Stats>(Stats.MessageType).Count;
            var deadline = DateTime.UtcNow + s_wait;
            while (Client.Events<Stats>(Stats.MessageType).Count == statsBefore)
            {
                Assert.True(DateTime.UtcNow < deadline, "ドラッグのあとの Stats が届かなかった");
                await Task.Delay(50);
            }
            Assert.All(Client.Events<Stats>(Stats.MessageType), s =>
            {
                Assert.True(s.DebugLayerEnabled);
                Assert.Equal(0, s.DebugLayerErrorCount);
            });
        }

        public void Dispose()
        {
            Gizmo.Dispose();
            Client.Dispose();
            _session.Dispose();
            _manager.Dispose();
            _parent.Dispose();
        }
    }

    private static (byte R, byte G, byte B) Pixel(PngDiff.Image image, int x, int y)
    {
        var offset = ((y * image.Width) + x) * 4;
        return (image.Rgba[offset], image.Rgba[offset + 1], image.Rgba[offset + 2]);
    }

    private static int MaxDifference((byte R, byte G, byte B) a, (byte R, byte G, byte B) b) =>
        Math.Max(Math.Abs(a.R - b.R), Math.Max(Math.Abs(a.G - b.G), Math.Abs(a.B - b.B)));

    [GpuDesktopFact]
    public async Task DraggingTheRightEdge_ResizesTheImage_AndMakesOneUndoEntry()
    {
        using var rig = new Rig();
        await rig.StartAsync();

        // ドラッグの前の絵。板の上の Image、選択の枠、つまみが、本番の描画の経路で出ている。
        var path = Path.Combine(Path.GetTempPath(), $"sd_ui_rect_drag_{Guid.NewGuid():N}.png");
        try
        {
            var result = await rig.Client.AskAsync<CaptureFrame, CaptureFrameResult>(
                CaptureFrame.MessageType,
                new CaptureFrame { ViewId = 0, Path = path, EditorOverlay = true, SettleFrames = 18 },
                s_wait);
            Assert.True(result.Written, result.Error);
            var image = PngDiff.Decode(path);
            Assert.Equal(Size, image.Width);
            Assert.Equal(Size, image.Height);

            var imageColor = ((byte)128, (byte)64, (byte)191);
            var inside = Pixel(image, 350, 380);
            Assert.True(MaxDifference(inside, imageColor) <= 1, $"(350, 380) は Image の色でない: {inside}");
            var outside = Pixel(image, 600, 600);
            Assert.True(MaxDifference(outside, inside) > 8, $"(600, 600) が Image と同じ色: {outside}");
            var frameColor = ((byte)255, (byte)102, (byte)0);
            Assert.Contains(
                Enumerable.Range(349, 3), y => MaxDifference(Pixel(image, 350, y), frameColor) <= 8);
            var handle = Pixel(image, (int)HandleX, (int)HandleY);
            Assert.True(MaxDifference(handle, ((byte)255, (byte)255, (byte)255)) <= 8, $"右の辺のつまみが白でない: {handle}");
        }
        finally
        {
            File.Delete(path);
        }

        var begin = await rig.DragRightEdgeAsync();
        Assert.Single(begin.Rects);
        Assert.Empty(begin.Entities);

        Assert.Equal(1, rig.Stack.UndoCount);
        Assert.InRange(rig.Field(RectTransformView.SizeDeltaField).X, 239.0, 241.0);
        Assert.InRange(rig.Field(RectTransformView.AnchoredPositionField).X, 419.0, 421.0);
        Assert.Equal(100.0, rig.Field(RectTransformView.SizeDeltaField).Y, 3);
        Assert.Equal(400.0, rig.Field(RectTransformView.AnchoredPositionField).Y, 3);

        rig.Stack.Undo();
        Assert.Equal((200.0, 100.0), rig.Field(RectTransformView.SizeDeltaField));
        Assert.Equal((400.0, 400.0), rig.Field(RectTransformView.AnchoredPositionField));

        await rig.AssertNoDebugLayerErrorsAsync();
    }

    // UI を描かない表示では、UI をクリックで選ばない。選んである UI の枠とつまみは残り、ドラッグはできる。
    [GpuDesktopFact]
    public async Task ViewsThatDoNotDrawUi_DoNotPickUi_ButStillDragTheSelectedRect()
    {
        using var rig = new Rig();
        await rig.StartAsync();

        void SetRenderMode(DrawMode draw, DebugViewMode debug) =>
            rig.Client.Send(EnvelopeKind.Command, SetViewOptions.MessageType, new SetViewOptions
            {
                RenderMode = new RenderMode { DrawMode = draw, DebugViewMode = debug },
            });

        foreach (var (draw, debug) in new[]
        {
            (DrawMode.Wireframe, DebugViewMode.None),
            (DrawMode.ShadedWireframe, DebugViewMode.None),
            (DrawMode.Shaded, DebugViewMode.Albedo),
        })
        {
            SetRenderMode(draw, debug);
            var pick = await rig.PickAtAsync();
            Assert.False(pick.Hit, $"{draw} / {debug} で UI が選ばれた: {pick.Guid}");

            var begin = await rig.DragRightEdgeAsync();
            Assert.Single(begin.Rects);
            // 次の表示でも同じつまみを引けるように、四角を戻す。
            rig.Stack.Undo();
            Assert.Equal((200.0, 100.0), rig.Field(RectTransformView.SizeDeltaField));
        }

        SetRenderMode(DrawMode.Shaded, DebugViewMode.None);
        await rig.WaitForImagePickAsync();
        await rig.AssertNoDebugLayerErrorsAsync();
    }

    // World Space の UI は、Scene View が描く表示（Shaded で、デバッグ表示なし）でだけ、描いて選ぶ。
    // 選んである UI の枠とつまみは残り、ドラッグはできる。Main Camera の無いシーンでも描く。
    [GpuDesktopFact]
    public async Task WorldUi_IsPickedOnlyInShaded()
    {
        using var rig = new Rig();
        rig.MakeCanvasWorldSpace();
        await rig.StartAsync();

        var shadedWithImage = await rig.CaptureImagePixelAsync();
        rig.SetRenderMode(DrawMode.ShadedWireframe, DebugViewMode.None);
        var wireframeWithImage = await rig.CaptureImagePixelAsync();

        rig.SetRenderMode(DrawMode.Shaded, DebugViewMode.None);
        rig.Scene.SetFields(s_image, "Image", [("enabled", JsonValue.Create(false))]);
        var deadline = DateTime.UtcNow + s_wait;
        while ((await rig.PickAtAsync()).Hit)
        {
            Assert.True(DateTime.UtcNow < deadline, "Image を無効にしても PickAt が当たる");
            await Task.Delay(100);
        }
        var shadedWithoutImage = await rig.CaptureImagePixelAsync();
        rig.SetRenderMode(DrawMode.ShadedWireframe, DebugViewMode.None);
        var wireframeWithoutImage = await rig.CaptureImagePixelAsync();

        Assert.True(MaxDifference(shadedWithImage, shadedWithoutImage) > 8,
            $"Shaded で World Space の UI が描かれていない: {shadedWithImage} / {shadedWithoutImage}");
        Assert.True(MaxDifference(wireframeWithImage, wireframeWithoutImage) <= 8,
            $"Shaded Wireframe で World Space の UI が描かれた: {wireframeWithImage} / {wireframeWithoutImage}");

        rig.SetRenderMode(DrawMode.Shaded, DebugViewMode.None);
        rig.Scene.SetFields(s_image, "Image", [("enabled", JsonValue.Create(true))]);
        await rig.WaitForImagePickAsync();

        foreach (var (draw, debug) in new[]
        {
            (DrawMode.Wireframe, DebugViewMode.None),
            (DrawMode.ShadedWireframe, DebugViewMode.None),
            (DrawMode.Shaded, DebugViewMode.Albedo),
        })
        {
            rig.SetRenderMode(draw, debug);
            var pick = await rig.PickAtAsync();
            Assert.False(pick.Hit, $"{draw} / {debug} で World Space の UI が選ばれた: {pick.Guid}");

            var begin = await rig.DragRightEdgeAsync();
            Assert.Single(begin.Rects);
            Assert.Empty(begin.Entities);
            // 次の表示でも同じつまみを引けるように、四角を戻す。
            rig.Stack.Undo();
            Assert.Equal((200.0, 100.0), rig.Field(RectTransformView.SizeDeltaField));
        }

        rig.SetRenderMode(DrawMode.Shaded, DebugViewMode.None);
        await rig.WaitForImagePickAsync();
        await rig.AssertNoDebugLayerErrorsAsync();
    }
}
