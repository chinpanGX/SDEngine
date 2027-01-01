using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 画面で作った Blend Tree が、保存したファイルに入る（L2）。ランタイムは起動しない。
// 操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class BlendTreeUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [DesktopFact]
    public void NewBlendTree_IsSaved()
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
            States = [new AnimatorStateData { FileId = 101, Name = "Idle" }],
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

        app.WaitForElementAnywhere("Inspector.AnimatorState.CreateBlendTree", s_wait)!.AsButton().Invoke();
        for (var i = 0; i < 2; i++)
        {
            app.WaitForElementAnywhere("Inspector.BlendTree.AddMotion", s_wait)!.AsButton().Invoke();
            Assert.NotNull(app.WaitForElementAnywhere($"Inspector.BlendTree.Children.{i}.Threshold", s_wait));
        }

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();

        AnimatorControllerData? saved = null;
        Assert.True(
            SpinWait.SpinUntil(() => (saved = TryRead(controller)) is { BlendTrees.Count: 1 }, s_wait),
            "保存した .controller に Blend Tree が無い");
        var tree = saved!.BlendTrees[0];
        Assert.Equal(new AnimatorMotionReference(tree.FileId, string.Empty, 0), saved.States[0].Motion);
        Assert.Equal(BlendTreeType.Simple1D, tree.Type);
        Assert.Equal([0, 1], tree.Children.Select(child => child.Threshold));
        Assert.Equal(("Blend", AnimatorParameterType.Float), (saved.Parameters[0].Name, saved.Parameters[0].Type));
        app.CloseNormally();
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
