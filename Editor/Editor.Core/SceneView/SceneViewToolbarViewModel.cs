using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// Scene View のツールバー（FR-SV-03）。いまは、カメラ設定の速度の数値欄だけ（3.4 節「カメラ速度の変え方」）。
/// 数値欄を変えたら <see cref="SceneViewOptions.CameraSpeed"/> を変える（送るのは <see cref="SceneViewOptions"/>）。
/// ランタイムが右ドラッグ中のホイールで速度を変えたら、<c>ViewCamera</c> の <c>speed</c> を受けて表示を直す。
/// Gizmos、Snap、描画モードなどのボタンは、それぞれの要件（FR-SV-06 など）がここに足す。
/// </summary>
public sealed class SceneViewToolbarViewModel : ObservableObject
{
    private readonly SceneViewOptions _options;

    public SceneViewToolbarViewModel(SceneViewOptions options, ViewCameraState cameraState)
    {
        _options = options;
        options.Changed += () => OnPropertyChanged(nameof(CameraSpeed));
        cameraState.Changed += viewId =>
        {
            if (viewId == options.ViewId && cameraState.LastCamera(viewId) is { } camera)
            {
                options.SetCameraSpeedFromRuntime(camera.Speed);
            }
        };
    }

    /// <summary>カメラ速度（メートル毎秒）。数値欄に結ぶ。範囲の外は <see cref="SceneViewOptions"/> が丸める。</summary>
    public double CameraSpeed
    {
        get => Math.Round(_options.CameraSpeed, 3);
        set
        {
            if (double.IsNaN(value) || double.IsInfinity(value))
            {
                // 数値でない入力は捨て、表示を今の値に戻す。
                OnPropertyChanged(nameof(CameraSpeed));
                return;
            }
            _options.CameraSpeed = (float)value;
            // 範囲に丸めた結果を、数値欄に見せる。
            OnPropertyChanged(nameof(CameraSpeed));
        }
    }
}
