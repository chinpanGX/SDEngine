using Xunit;

namespace SDEngine.Editor.UiTests;

// Game View のメインカメラ（L2。UI 自動化）: デモのシーンを開くと、Game View の Camera 欄にメインカメラ（Tag が MainCamera
// のカメラ）の名前が出る。メインカメラが無いと、Camera 欄は「なし」のままで、絵の上に No Main Camera が出る。
public sealed class GameViewMainCameraUiTests
{
    private const string DemoScene = "Samples/Demo/Assets/Scenes/demo_outdoor.scene";
    private const string MainCameraName = "Main Camera";

    [GpuDesktopFact]
    public void DemoSceneShowsMainCameraNameInCameraField()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene(DemoScene, select: MainCameraName);
        PlayInputTests.SelectGameTab(app);
        PlayInputTests.WaitUntil(
            () => app.FindElementAnywhere("GameView.Toolbar.Camera")?.Name == MainCameraName,
            $"Game View の Camera 欄に「{MainCameraName}」が出る");
        app.CloseNormally();
    }
}
