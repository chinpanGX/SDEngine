using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Integration;

// Material / Lighting のデバッグ表示（L2-i）:Material / Lighting パネルと Scene View のデバッグ表示が同じ値を共有する。
// パネルで変える → RenderModeChanged で Scene View の値が変わる。Scene View で変える → パネルの値が変わる。
public sealed class DebugViewSharingTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);
    private const int Width = 800;
    private const int Height = 600;

    [GpuDesktopFact]
    public async Task Panel_and_scene_view_share_the_debug_view()
    {
        using var project = TempFolder.Create();
        using var parent = TestParentWindow.Create();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--test-mode", "--project-dir", project.Path]);
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        using var session = new SyncSession(manager.Channel, new SceneDocument(), schema, null, TimeProvider.System, new SyncSessionOptions());
        manager.AttachSync(session);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        client.Send(EnvelopeKind.Command, ViewAttach.MessageType, new ViewAttach
        {
            ParentHwnd = parent.Handle.ToInt64(),
            Width = Width,
            Height = Height,
            Dpi = 96,
        });
        await client.WaitForEventAsync<ViewReady>(ViewReady.MessageType, _ => true, s_wait);

        // パネル → Scene View
        var panels = await client.AskAsync<DebugGetPanels, DebugGetPanelsResult>(DebugGetPanels.MessageType, new DebugGetPanels());
        client.Send(EnvelopeKind.Command, DebugSetWidget.MessageType, new DebugSetWidget
        {
            Panel = "Material",
            Widget = "view",
            Revision = panels.Revision,
            Value = JsonValue.Create("Metallic"),
        });
        var changed = await client.WaitForEventAsync<RenderModeChanged>(
            RenderModeChanged.MessageType, message => message.RenderMode.DebugViewMode == DebugViewMode.Metallic, s_wait);
        Assert.Equal(SceneViewViewModel.SceneViewId, changed.ViewId);

        // Scene View → パネル（Lighting。Material の値だったものは None に戻る）。SceneViewOptions の変更が Runtime に届き、
        // Lighting パネルの値に出ることを DebugValues で確かめる。
        var options = new SceneViewOptions(manager.Channel)
        {
            DebugViewMode = DebugViewMode.LightingOnly,
        };
        client.Send(EnvelopeKind.Command, DebugSubscribe.MessageType, new DebugSubscribe { Panels = ["Lighting"], Hz = 10 });
        await client.WaitForEventAsync<DebugValues>(
            DebugValues.MessageType, values => values.Values?.ToJsonString().Contains("Lighting Only") == true, s_wait);
    }
}
