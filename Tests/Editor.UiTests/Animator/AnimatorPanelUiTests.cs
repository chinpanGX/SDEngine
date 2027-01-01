using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Animator のパネルで足した状態と遷移が、保存したファイルに入る（L2）。ランタイムは起動しない。
// 操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class AnimatorPanelUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [DesktopFact]
    public void AddStatesAndTransition_AreSaved()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var controller = Path.Combine(project, "Assets", "Hero.controller");
        // 保存の確認の窓を出さないために、ファイルのあるシーンを開く。
        var scene = Path.Combine(project, "Assets", "Scenes", "inspector_basic.scene");
        Directory.CreateDirectory(Path.GetDirectoryName(scene)!);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "inspector_basic.scene"), scene);
        File.WriteAllText(controller, AnimatorControllerSerializer.Write(new AnimatorControllerDocument(controller, new AnimatorControllerData())));

        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project,
            "--no-spawn", "--test-scene", scene, "--select-asset", "Assets/Hero.controller");
        app.WaitForElementAnywhere("Menu.Window", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Animation", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Animator", s_wait)!.AsMenuItem().Invoke();

        var addState = app.WaitForElementAnywhere("Animator.AddState", s_wait);
        Assert.NotNull(addState);
        addState.AsButton().Invoke();
        addState.AsButton().Invoke();

        var list = app.WaitForElementAnywhere("Animator.Nodes", s_wait);
        Assert.NotNull(list);
        AutomationElement[] states = [];
        Assert.True(
            SpinWait.SpinUntil(() => (states = StateItems(list)).Length == 2, s_wait),
            $"状態の箱が 2 つにならない: {states.Length}");
        var first = states.Single(state => state.Name == "New State");
        var second = states.Single(state => state.Name == "New State 0");

        first.Patterns.SelectionItem.Pattern.Select();
        app.WaitForElementAnywhere("Animator.MakeTransition", s_wait)!.AsButton().Invoke();
        second.Patterns.SelectionItem.Pattern.Select();

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();

        AnimatorControllerData? saved = null;
        Assert.True(
            SpinWait.SpinUntil(() => (saved = TryRead(controller)) is { States.Count: 2 }, s_wait),
            "保存した .controller に、状態が 2 つ入らない");
        var from = saved!.States.Single(state => state.Name == "New State");
        var to = saved.States.Single(state => state.Name == "New State 0");
        Assert.Equal(to.FileId, Assert.Single(from.Transitions).Destination);
        Assert.Empty(to.Transitions);
        Assert.Equal(from.FileId, saved.DefaultState);
        app.CloseNormally();
    }

    // 状態の箱の AutomationId は「Animator.Node.<番号>」。Entry、Any State、Exit は、番号でなく種類の名前が付く。
    private static AutomationElement[] StateItems(AutomationElement list)
    {
        return
        [
            .. list.FindAllDescendants(factory => factory.ByControlType(ControlType.ListItem))
                .Where(item => item.Properties.AutomationId.ValueOrDefault is { } id
                    && id.StartsWith("Animator.Node.", StringComparison.Ordinal) && char.IsAsciiDigit(id[^1])),
        ];
    }

    private static AnimatorControllerData? TryRead(string path)
    {
        try
        {
            return AnimatorControllerSerializer.ReadFile(path).Data;
        }
        catch (Exception e) when (e is IOException or AnimatorControllerException)
        {
            // エディタが書いている途中。
            return null;
        }
    }
}
