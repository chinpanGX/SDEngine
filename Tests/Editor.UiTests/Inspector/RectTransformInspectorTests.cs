using System.Globalization;
using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Rect Transform の Inspector（L2。UI 自動化）: プリセットを選ぶと、Inspector の値が変わる。伸ばすプリセットでは、欄が
// Left、Right、Top、Bottom に替わる。根の Canvas の行は編集できない。親の大きさには、Game View の描く大きさが届く。
// Alt を押す操作は、本物のキーボードを使わないので、単体テストだけで見る。
public sealed class RectTransformInspectorTests
{
    // Canvas（根）の下に Panel（400×300）、その下に Box（位置 (10, 20)、大きさ 100×50）。
    private const string Scene = "Tests/Scenes/inspector_rect_transform.scene";
    private const string Id = "Inspector.RectTransform";

    private static readonly TimeSpan s_popupTimeout = TimeSpan.FromSeconds(10);
    private static readonly TimeSpan s_gameViewTimeout = TimeSpan.FromSeconds(60);

    private static float Number(EditorApp app, string automationId)
    {
        return float.Parse(app.Inspector().TextBox(automationId).Text, CultureInfo.InvariantCulture);
    }

    // ポップアップの中のボタンは、別の窓に出る。
    private static void SelectPreset(EditorApp app, string key)
    {
        app.Inspector().Invoke($"{Id}.Preset");
        var button = app.WaitForElementAnywhere($"{Id}.Preset.{key}", s_popupTimeout);
        Assert.NotNull(button);
        button.AsButton().Invoke();
    }

    [DesktopFact]
    public void SelectingAPresetChangesTheValues()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Box");
        Assert.Equal(0.5f, Number(app, $"{Id}.anchorMin.Y"));
        Assert.Equal(10f, Number(app, $"{Id}.Horizontal.PosX"));
        Assert.Equal(20f, Number(app, $"{Id}.Vertical.PosY"));

        SelectPreset(app, "TopLeft");

        PlayInputTests.WaitUntil(() => Number(app, $"{Id}.anchorMin.Y") == 1f, "Anchor Min の Y が 1 になる");
        Assert.Equal(210f, Number(app, $"{Id}.Horizontal.PosX"), 0.01f);
        Assert.Equal(-130f, Number(app, $"{Id}.Vertical.PosY"), 0.01f);
        app.CloseNormally();
    }

    [DesktopFact]
    public void StretchPresetSwitchesTheFields()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Box");
        Assert.True(app.Inspector().Exists($"{Id}.Horizontal.PosX"));

        SelectPreset(app, "StretchStretch");

        PlayInputTests.WaitUntil(() => app.Inspector().Exists($"{Id}.Horizontal.Left"), "横の行が Left と Right に替わる");
        Assert.Equal(160f, Number(app, $"{Id}.Horizontal.Left"), 0.01f);
        Assert.Equal(140f, Number(app, $"{Id}.Horizontal.Right"), 0.01f);
        Assert.Equal(105f, Number(app, $"{Id}.Vertical.Top"), 0.01f);
        Assert.Equal(145f, Number(app, $"{Id}.Vertical.Bottom"), 0.01f);
        Assert.False(app.Inspector().Exists($"{Id}.Horizontal.PosX"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void RootCanvasFieldsAreDisabled()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Canvas");

        Assert.False(app.Inspector().IsEnabled($"{Id}.Preset"));
        Assert.False(app.Inspector().IsEnabled($"{Id}.Horizontal.PosX"));
        // Transform の行は、根の Canvas でも編集できる。
        Assert.True(app.Inspector().IsEnabled("Inspector.Transform.localScale.X"));
        app.CloseNormally();
    }

    [GpuDesktopFact]
    public void PresetUsesTheGameViewSize()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene(Scene, select: "Panel");
        PlayInputTests.SelectGameTab(app);
        PlayInputTests.WaitUntil(
            () => (app.FindElementAnywhere("GameView.Host")?.Properties.ItemStatus.ValueOrDefault ?? string.Empty)
                .StartsWith("attach=1", StringComparison.Ordinal),
            "Game View がランタイムにつながる");
        SelectResolution(app, "1280x720");

        // 大きさは、ランタイムが次のフレームで送る。届くまで、中央に戻してから左上を選び直す。
        // Panel は根の Canvas の子なので、左上のアンカーでの Pos X は、画面の幅の半分になる。
        var deadline = DateTime.UtcNow + s_gameViewTimeout;
        var posX = float.NaN;
        while (DateTime.UtcNow < deadline && posX != 640f)
        {
            SelectPreset(app, "MiddleCenter");
            var box = app.Inspector().TextBox($"{Id}.Horizontal.PosX");
            box.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            box.Text = "0";
            app.Inspector().TextBox($"{Id}.pivot.X").Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            SelectPreset(app, "TopLeft");
            posX = Number(app, $"{Id}.Horizontal.PosX");
        }

        Assert.Equal(640f, posX);
        app.CloseNormally();
    }

    // Canvas の下に Panel（400×200。縦の Layout Group。Padding は左 10、右 20、上 30、下 40。Control Child Size は偽）、
    // その下に A（保存した位置は (7, 9)、大きさ 50×20）。並べた位置は、X が 10 + 50 × 0.5、Y が −30 − 20 × 0.5。
    [GpuDesktopFact]
    public void DrivenFieldsShowTheRuntimeValues()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene("Tests/Scenes/inspector_ui_driven.scene", select: "A");

        // 値は、ランタイムが配置を計算したあとに届く。届くまでは、保存した値が出る。
        PlayInputTests.WaitUntil(
            () => Math.Abs(Number(app, $"{Id}.Horizontal.PosX") - 35f) <= 0.01f,
            "Pos X に、ランタイムが並べた値が出る");
        Assert.Equal(-40f, Number(app, $"{Id}.Vertical.PosY"), 0.01f);
        Assert.False(app.Inspector().IsEnabled($"{Id}.Horizontal.PosX"));
        Assert.False(app.Inspector().IsEnabled($"{Id}.Vertical.PosY"));
        Assert.True(app.Inspector().IsEnabled($"{Id}.Horizontal.Width"));
        Assert.Contains("Vertical Layout Group", app.Inspector().Text($"{Id}.Driven"), StringComparison.Ordinal);
        app.CloseNormally();
    }

    private static void SelectResolution(EditorApp app, string name)
    {
        var combo = app.FindElementAnywhere("GameView.Toolbar.Res")?.AsComboBox();
        Assert.NotNull(combo);
        combo.Expand();
        var item = combo.Items.FirstOrDefault(
            candidate => candidate.Name == name || candidate.FindFirstDescendant(cf => cf.ByName(name)) is not null);
        Assert.NotNull(item);
        item.Patterns.SelectionItem.Pattern.Select();
        combo.Collapse();
    }
}
