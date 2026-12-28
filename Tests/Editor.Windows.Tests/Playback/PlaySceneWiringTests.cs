using System.IO;
using System.Windows.Controls;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Tests;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Shell;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Playback;

// 本物の窓が、開いているシーンのパスを、再生のボタンにつないでいる。
public sealed class PlaySceneWiringTests
{
    [Fact]
    public void PlayButton_SendsTheOpenScenePath() => StaTest.Run(() =>
    {
        using var project = CreateProject();
        var scenePath = Path.Combine(project.Path, "Assets", "Scenes", "A.scene");
        var runtime = new FakeRuntime();
        using var connection = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint);
        using var host = MainWindowTestHost.Show(
            projectRoot: project.Path,
            testScene: TestSceneOptions.FromArgs([TestSceneOptions.TestSceneArgument, scenePath]),
            connection: connection);
        runtime.Endpoint.RaiseConnected();
        var play = host.FindByAutomationId<Button>("Playback.Play");

        play.Command.Execute(null);
        Assert.Equal([("SetPlayScene", "Assets/Scenes/A.scene"), ("SetPlayState", PlaybackViewModel.Playing)], PlayMessages(runtime));

        // 偽物のランタイムは PlayStateChanged を返さないので、状態は停止のまま。もう一度押すと、また再生を頼む。
        var sceneView = Assert.IsType<SceneViewViewModel>(host.Panels.ViewModelProvider!(typeof(SceneViewViewModel)));
        Assert.True(sceneView.PrefabStage!.Open("Assets/Box.prefab"));
        play.Command.Execute(null);
        Assert.Equal(
            [("SetPlayScene", string.Empty), ("SetPlayState", PlaybackViewModel.Playing)],
            PlayMessages(runtime).Skip(2));
    });

    private static List<(string Type, string Value)> PlayMessages(FakeRuntime runtime)
    {
        return runtime.Endpoint.SentEnvelopes
            .Where(envelope => envelope.Type is SetPlayScene.MessageType or SetPlayState.MessageType)
            .Select(envelope => (
                envelope.Type,
                envelope.Type == SetPlayScene.MessageType
                    ? envelope.ReadBody<SetPlayScene>().Path
                    : envelope.ReadBody<SetPlayState>().State))
            .ToList();
    }

    // 根が 1 つだけの Prefab。中身は、シーンと同じ書き方。
    private const string BoxPrefab = """
        %YAML 1.1
        %TAG !u! tag:unity3d.com,2011:
        --- !u!1 &100
        GameObject:
          serializedVersion: 1
          m_EntityGuid: b1b1b1b1b1b1b1b1b1b1b1b1b1b1b101
          m_Name: "Box"
          m_IsActive: 1
          m_TagString: "Untagged"
          m_Layer: 0
          m_StaticEditorFlags: 0
          m_Component:
          - component: {fileID: 101}
        --- !u!4 &101
        Transform:
          serializedVersion: 1
          m_GameObject: {fileID: 100}
          m_LocalPosition: {x: 0, y: 0, z: 0}
          m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}
          m_LocalScale: {x: 1, y: 1, z: 1}
          m_Children: []
          m_Father: {fileID: 0}

        """;

    private static TempFolder CreateProject()
    {
        var folder = TempFolder.Create();
        Directory.CreateDirectory(Path.Combine(folder.Path, "Assets", "Scenes"));
        File.Copy(
            Path.Combine(RepoFile.Root, "Tests", "Scenes", "inspector_basic.scene"),
            Path.Combine(folder.Path, "Assets", "Scenes", "A.scene"));
        // .meta は、窓を開いたときにエディタが作る。
        File.WriteAllText(Path.Combine(folder.Path, "Assets", "Box.prefab"), BoxPrefab);
        return folder;
    }
}
