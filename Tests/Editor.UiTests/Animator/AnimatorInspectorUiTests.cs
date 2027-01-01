using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 遷移の Inspector で変えた値が、保存したファイルに入る（L2）。ランタイムは起動しない。
// 操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class AnimatorInspectorUiTests
{
    private const string Transition = "Inspector.AnimatorTransition.";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [DesktopFact]
    public void TransitionDuration_ChangesTheFile()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var controller = Path.Combine(project, "Assets", "Hero.controller");
        // 保存の確認の窓を出さないために、ファイルのあるシーンを開く。
        var scene = Path.Combine(project, "Assets", "Scenes", "inspector_basic.scene");
        Directory.CreateDirectory(Path.GetDirectoryName(scene)!);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "inspector_basic.scene"), scene);
        File.WriteAllText(controller, AnimatorControllerSerializer.Write(new AnimatorControllerDocument(controller, new AnimatorControllerData
        {
            States =
            [
                new AnimatorStateData { FileId = 101, Name = "Idle", Transitions = [new AnimatorTransitionData { FileId = 201, Destination = 102 }] },
                new AnimatorStateData { FileId = 102, Name = "Walk", Position = new GraphPosition(0, 200) },
            ],
            DefaultState = 101,
        })));

        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project,
            "--no-spawn", "--test-scene", scene, "--select-asset", "Assets/Hero.controller");
        app.WaitForElementAnywhere("Menu.Window", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Animation", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Animator", s_wait)!.AsMenuItem().Invoke();

        var list = app.WaitForElementAnywhere("Animator.Nodes", s_wait);
        Assert.NotNull(list);
        AutomationElement? idle = null;
        Assert.True(
            SpinWait.SpinUntil(
                () => (idle = list.FindAllDescendants(factory => factory.ByControlType(ControlType.ListItem))
                    .FirstOrDefault(item => item.Name == "Idle")) is not null,
                s_wait),
            "状態の箱が出ない");
        idle!.Patterns.SelectionItem.Pattern.Select();
        // Animator は Inspector と同じ段にタブで開くので、Inspector が裏にある。
        RenderGraphViewerAppExtensions.ShowPanelTab(app, "Inspector");

        var row = app.WaitForElementAnywhere("Inspector.AnimatorState.Transitions.0", s_wait);
        Assert.NotNull(row);
        row.Patterns.SelectionItem.Pattern.Select();

        var duration = app.WaitForElementAnywhere(Transition + "Duration", s_wait);
        Assert.NotNull(duration);
        duration.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
        duration.Patterns.Value.Pattern.SetValue("0.5");
        app.WaitForElementAnywhere(Transition + "ExitTime", s_wait)!.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();

        float? saved = null;
        Assert.True(
            SpinWait.SpinUntil(() => (saved = TryReadDuration(controller)) == 0.5f, s_wait),
            $"保存した .controller の Transition Duration が 0.5 にならない: {saved}");
        app.CloseNormally();
    }

    private static float? TryReadDuration(string path)
    {
        try
        {
            return AnimatorControllerSerializer.ReadFile(path).Data.States[0].Transitions[0].Duration;
        }
        catch (Exception e) when (e is IOException or AnimatorControllerException)
        {
            // エディタが書いている途中。
            return null;
        }
    }
}
