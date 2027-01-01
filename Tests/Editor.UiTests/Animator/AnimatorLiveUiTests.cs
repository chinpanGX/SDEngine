using System.Text.Json.Nodes;
using FlaUI.Core.AutomationElements;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.UiTests.Debugger;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 再生すると、Animator のパネルの今の状態の箱が強調される（L2）。本物の Editor.exe が、実際の Runtime.exe につなぐ。
// 操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class AnimatorLiveUiTests
{
    private const string ControllerGuid = "e1e1e1e1e1e1e1e1e1e1e1e1e1e1e101";
    private const long Idle = 101;
    private const long Walk = 102;

    private static readonly TimeSpan s_launchWait = TimeSpan.FromSeconds(30);

    [DesktopFact]
    public void Play_HighlightsTheDefaultState()
    {
        PlayHighlightsTheDefaultState(TimeSpan.FromSeconds(15), "--runtime-arg", "--null-render");
    }

    [GpuDesktopFact]
    public void Play_HighlightsTheDefaultState_OnTheGpuRuntime()
    {
        PlayHighlightsTheDefaultState(
            TimeSpan.FromSeconds(30), "--runtime-arg", "--debug-layer", "--runtime-arg", "--test-mode");
    }

    private static void PlayHighlightsTheDefaultState(TimeSpan wait, params string[] runtimeArguments)
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var scene = WriteProject(project);

        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project,
            ["--test-scene", scene, "--select", "Hero", .. runtimeArguments]);
        app.WaitForElementAnywhere("Menu.Window", s_launchWait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Animation", s_launchWait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Animator", s_launchWait)!.AsMenuItem().Invoke();
        var idle = app.WaitForElementAnywhere($"Animator.Node.{Idle}", s_launchWait);
        var walk = app.WaitForElementAnywhere($"Animator.Node.{Walk}", s_launchWait);
        Assert.NotNull(idle);
        Assert.NotNull(walk);
        app.ObserveText("Status.Connection", until: "Runtime: Connected", s_launchWait);
        Assert.Equal(string.Empty, StatusOf(idle));

        app.Play();
        Assert.True(SpinWait.SpinUntil(() => StatusOf(idle) == "Active", wait), $"Idle の箱が Active にならない: {StatusOf(idle)}");
        Assert.Equal(string.Empty, StatusOf(walk));

        // 同じボタンで止まる。
        app.Play();
        Assert.True(SpinWait.SpinUntil(() => StatusOf(idle).Length == 0, wait), $"止めても、Idle の箱が {StatusOf(idle)} のまま");
        Assert.Equal(string.Empty, StatusOf(walk));
        app.CloseNormally();
    }

    private static string StatusOf(AutomationElement node) => node.Properties.ItemStatus.ValueOrDefault ?? string.Empty;

    // Controller と、それを指す Animator のエンティティ 1 つのシーンを書く。返すのは、シーンのパス。
    private static string WriteProject(string project)
    {
        var controller = Path.Combine(project, "Assets", "Hero.controller");
        var scenePath = Path.Combine(project, "Assets", "Scenes", "hero.scene");
        Directory.CreateDirectory(Path.GetDirectoryName(scenePath)!);
        var data = new AnimatorControllerData
        {
            States =
            [
                new AnimatorStateData { FileId = Idle, Name = "Idle", Position = new GraphPosition(300, 0) },
                new AnimatorStateData { FileId = Walk, Name = "Walk", Position = new GraphPosition(300, 100) },
            ],
            DefaultState = Idle,
        };
        File.WriteAllText(controller, AnimatorControllerSerializer.Write(new AnimatorControllerDocument(controller, data)));
        File.WriteAllText(
            controller + ".meta", $"fileFormatVersion: 2\nguid: {ControllerGuid}\nDefaultImporter:\n  userData: \"\"\n");

        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create("Hero"));
        var animator = ComponentData.CreateDefault(schema, "Animator");
        animator.Set("controller", new JsonObject { ["guid"] = ControllerGuid, ["fileID"] = 9100000 });
        var scene = new SceneDocument();
        scene.CreateEntity(EntityId.NewId(), null, 0, [info, ComponentData.CreateDefault(schema, "Transform"), animator]);
        File.WriteAllText(scenePath, SceneYaml.Write(scene, schema));
        return scenePath;
    }
}
