using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests.Playback;

// 再生中の Hierarchy が、ランタイムの木を出す（L2。UI 自動化）。本物の Editor.exe と Runtime.exe をつなぐ。
// 再生中の動きは、SceneSwitchScript.dll の SceneSwitchSystem に、エンティティの名前で頼む。
// ボタンは UIA の Invoke で押す（実際のマウスとキーボードは使わない）。
public sealed class PlayHierarchyUiTests
{
    private const string Play = "Playback.Play";
    private const string Keep = "FixtureKeep";
    private const string LoadB = "FixtureLoadScene:B";
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [DesktopFact]
    public void Play_ShowsInstantiatedEntities()
    {
        ShowsInstantiatedEntities("--null-render");
    }

    [DesktopFact]
    public void Play_ShowsTheSwitchedSceneHeader()
    {
        using var project = new PlayProject(LoadB, Keep);
        using var app = project.Launch("--null-render");
        app.ObserveText("Status.Connection", until: "Runtime: Connected", TimeSpan.FromSeconds(30));
        // 編集中は、開いているシーンの行（A）が 1 つ出る。再生中は、ランタイムの見出しに替わる。
        WaitUntil(app, () => HasRow(app, "A") && HasRow(app, LoadB), "編集中のシーンの行が出る");

        Press(app, Play);
        WaitUntil(app, () => HasRow(app, "B") && HasRow(app, "DontDestroyOnLoad") && !HasRow(app, "A"), "見出しが B と DontDestroyOnLoad になる");
        Assert.True(HasRow(app, "InB"));
        Assert.True(HasRow(app, Keep));

        Press(app, Play);
        WaitUntil(app, () => HasRow(app, "A") && HasRow(app, LoadB) && !HasRow(app, "B") && !HasRow(app, "DontDestroyOnLoad"), "止めると A に戻る");
        Assert.False(HasRow(app, "InB"));
        app.CloseNormally();
    }

    [GpuDesktopFact]
    public void Play_ShowsTheHierarchy_OnTheGpuRuntime()
    {
        ShowsInstantiatedEntities("--debug-layer");
    }

    private static void ShowsInstantiatedEntities(string runtimeArgument)
    {
        const string Trigger = "FixtureInstantiate:" + PlayProject.SpawnedGuid;
        using var project = new PlayProject(Trigger);
        using var app = project.Launch(runtimeArgument);
        app.ObserveText("Status.Connection", until: "Runtime: Connected", TimeSpan.FromSeconds(30));
        WaitUntil(app, () => HasRow(app, Trigger), "編集中のシーンの行が出る");
        Assert.False(HasRow(app, PlayProject.SpawnedName));

        Press(app, Play);
        WaitUntil(app, () => HasRow(app, PlayProject.SpawnedName), "Instantiate したものの行が出る");

        Press(app, Play);
        WaitUntil(app, () => !HasRow(app, PlayProject.SpawnedName) && HasRow(app, Trigger), "止めると、Instantiate したものの行が消え、編集中の行に戻る");
        if (runtimeArgument == "--debug-layer")
        {
            // エラーか警告があると、後ろに件数が付く。
            Assert.Equal("Debug Layer ON", app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Status.DebugLayer"))?.Name);
        }
        app.CloseNormally();
    }

    private static bool HasRow(EditorApp app, string name)
    {
        return app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyList"))
            ?.FindFirstChild(cf => cf.ByControlType(ControlType.ListItem).And(cf.ByName(name))) is not null;
    }

    private static void Press(EditorApp app, string id) =>
        (app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId(id)) ?? throw new InvalidOperationException($"ボタン（{id}）が無い"))
            .Patterns.Invoke.Pattern.Invoke();

    private static void WaitUntil(EditorApp app, Func<bool> condition, string what)
    {
        if (!SpinWait.SpinUntil(condition, s_wait))
        {
            var rows = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyList"))
                ?.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)).Select(row => row.Name) ?? [];
            Assert.Fail($"{s_wait.TotalSeconds} 秒以内に起きなかった: {what}。行: [{string.Join(", ", rows)}]");
        }
    }
}
