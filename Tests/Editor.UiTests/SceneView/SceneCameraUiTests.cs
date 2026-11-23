using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// FR-SV-03 の受け入れ条件 4（L2。UI 自動化）。本物の Editor.exe が、実際の Runtime.exe を GPU と Debug Layer を有効にして起動し、
// Scene パネルの子ウィンドウへマウスのメッセージ（WM_RBUTTONDOWN、WM_MOUSEMOVE、WM_RBUTTONUP）を直接送る。実際のカーソルとフォーカスは
// 動かさない（利用者の入力を奪わないため。NoRealInputGuardTests）。カメラの向きは、入れ物の ItemStatus（ヨーとピッチ）で読み、符号だけを見る。
// 別プロセスの子ウィンドウへ PostMessage で送れる（子ウィンドウは同じ UI スレッドの窓として、メッセージを受ける）かは、このテストが確かめる。
// GPU もデスクトップも要る（無いときは理由付きで SKIP。そのときは統合テスト SceneCameraIntegrationTests だけで判定し、実機の操作は最後の人の確認 L3）。
public sealed class SceneCameraUiTests
{
    private const uint WM_MOUSEMOVE = 0x0200;
    private const uint WM_RBUTTONDOWN = 0x0204;
    private const uint WM_RBUTTONUP = 0x0205;
    private const uint MK_RBUTTON = 0x0002;

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    private static (float Yaw, float Pitch) WaitForAngles(SceneViewElements view, Func<(float Yaw, float Pitch), bool> predicate, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        (float Yaw, float Pitch)? last = null;
        while (DateTime.UtcNow < deadline)
        {
            last = view.CameraAngles();
            if (last is { } angles && predicate(angles))
            {
                return angles;
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に {what} にならなかった。最後に読んだ ItemStatus: '{view.Status()}'");
    }

    [GpuDesktopFact]
    public void RightDragToTheRightRaisesTheYaw_AndUpRaisesThePitch()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();
        var rect = NativeWindows.GetScreenRect(child);
        var (centerX, centerY) = (rect.Width / 2, rect.Height / 2);

        // 右ボタンを押したまま、右へ 100 画素、上へ 40 画素（実際のカーソルは動かさない）。
        NativeWindows.PostMouse(child, WM_RBUTTONDOWN, centerX, centerY, MK_RBUTTON);
        for (var step = 1; step <= 5; step++)
        {
            NativeWindows.PostMouse(child, WM_MOUSEMOVE, centerX + (20 * step), centerY - (8 * step), MK_RBUTTON);
        }
        NativeWindows.PostMouse(child, WM_RBUTTONUP, centerX + 100, centerY - 40);

        var (yaw, pitch) = WaitForAngles(view, angles => angles.Yaw > 1f, "ヨーが増える");
        // 符号だけを見る: 右へ動かすとヨーが増え（右を向く）、上へ動かすとピッチが増える（上を向く）。
        Assert.True(yaw > 0, $"右ドラッグで右へ動かしたのに、ヨーが増えていない: yaw={yaw}");
        Assert.True(pitch > 0, $"右ドラッグで上へ動かしたのに、ピッチが増えていない: pitch={pitch}");
        Console.WriteLine($"[RECORD] FR-SV-03 UI 自動化: PostMessage で子ウィンドウへ右ドラッグを送れた（yaw={yaw:F1}、pitch={pitch:F1}）");
        app.CloseNormally();
    }

    [GpuDesktopFact]
    public void RightDragToTheLeftLowersTheYaw()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();
        var rect = NativeWindows.GetScreenRect(child);
        var (centerX, centerY) = (rect.Width / 2, rect.Height / 2);

        NativeWindows.PostMouse(child, WM_RBUTTONDOWN, centerX, centerY, MK_RBUTTON);
        NativeWindows.PostMouse(child, WM_MOUSEMOVE, centerX - 60, centerY, MK_RBUTTON);
        NativeWindows.PostMouse(child, WM_MOUSEMOVE, centerX - 120, centerY, MK_RBUTTON);
        NativeWindows.PostMouse(child, WM_RBUTTONUP, centerX - 120, centerY);

        var (yaw, _) = WaitForAngles(view, angles => angles.Yaw < -1f, "ヨーが減る");
        Assert.True(yaw < 0, $"左へ動かしたのに、ヨーが減っていない: yaw={yaw}");
        app.CloseNormally();
    }
}
