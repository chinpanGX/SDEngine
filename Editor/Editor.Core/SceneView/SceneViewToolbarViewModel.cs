using System.Globalization;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// Scene View のツールバー。カメラ設定の速度の数値欄と、Snap の刻み、Gizmos メニューの Grid、Icons、Volume の切り替え。
/// 数値欄を変えたら <see cref="SceneViewOptions.CameraSpeed"/> を変える（送るのは <see cref="SceneViewOptions"/>）。
/// ランタイムが右ドラッグ中のホイールで速度を変えたら、<c>ViewCamera</c> の <c>speed</c> を受けて表示を直す。
/// 切り替えも <see cref="SceneViewOptions"/> の値を変えるだけで、Undo には積まない。描画モードとデバッグ表示のドロップダウンも同じ。ランタイムから届いた値（<c>RenderModeChanged</c>）は <see cref="SceneViewOptions.SetRenderModeFromRuntime"/> が取り込み、送り返さない。
/// </summary>
public sealed class SceneViewToolbarViewModel : ObservableObject
{
    private readonly SceneViewOptions _options;

    public SceneViewToolbarViewModel(SceneViewOptions options, ViewCameraState cameraState)
    {
        _options = options;
        Snap = new SnapSettingsViewModel(options);
        ToggleGridCommand = new RelayCommand(() => _options.ShowGrid = !_options.ShowGrid);
        ToggleIconsCommand = new RelayCommand(() => _options.ShowIcons = !_options.ShowIcons);
        ToggleVolumeCommand = new RelayCommand(() => _options.ShowVolume = !_options.ShowVolume);
        options.Changed += () =>
        {
            OnPropertyChanged(nameof(CameraSpeed));
            OnPropertyChanged(nameof(SnapButtonText));
            OnPropertyChanged(nameof(ShowGrid));
            OnPropertyChanged(nameof(ShowIcons));
            OnPropertyChanged(nameof(ShowVolume));
            OnPropertyChanged(nameof(ShowStats));
            OnPropertyChanged(nameof(SelectedDrawMode));
            OnPropertyChanged(nameof(SelectedDebugViewMode));
        };
        cameraState.Changed += viewId =>
        {
            if (viewId == options.ViewId && cameraState.LastCamera(viewId) is { } camera)
            {
                options.SetCameraSpeedFromRuntime(camera.Speed);
            }
        };
    }

    /// <summary>グリッドスナップの刻み（Snap の小さな画面の 3 つの数値欄）。</summary>
    public SnapSettingsViewModel Snap { get; }

    /// <summary>Snap ボタンの文字（移動の刻み。例 <c>Snap 0.25</c>）。</summary>
    public string SnapButtonText => string.Create(CultureInfo.InvariantCulture, $"Snap {Snap.MoveStep:0.###}");

    /// <summary>ツールバーの Stats のトグル（既定はオフ）。</summary>
    public bool ShowStats
    {
        get => _options.ShowStats;
        set => _options.ShowStats = value;
    }

    /// <summary>Gizmos メニューの Grid（チェックに結ぶ）。</summary>
    public bool ShowGrid
    {
        get => _options.ShowGrid;
        set => _options.ShowGrid = value;
    }

    /// <summary>Gizmos メニューの Icons。</summary>
    public bool ShowIcons
    {
        get => _options.ShowIcons;
        set => _options.ShowIcons = value;
    }

    /// <summary>Gizmos メニューの Volume。</summary>
    public bool ShowVolume
    {
        get => _options.ShowVolume;
        set => _options.ShowVolume = value;
    }

    public IRelayCommand ToggleGridCommand { get; }

    public IRelayCommand ToggleIconsCommand { get; }

    public IRelayCommand ToggleVolumeCommand { get; }

    /// <summary>描画モードの選択肢（Shaded、Wireframe、Shaded Wireframe）。ドロップダウンに結ぶ。</summary>
    public IReadOnlyList<DrawMode> DrawModes { get; } = Enum.GetValues<DrawMode>();

    /// <summary>デバッグ表示の選択肢（None が Lit）。ドロップダウンに結ぶ。残りの項目は Rendering Debugger の機能が足す。</summary>
    public IReadOnlyList<DebugViewMode> DebugViewModes { get; } = Enum.GetValues<DebugViewMode>();

    /// <summary>選んだ描画モード。選んだら <see cref="SceneViewOptions.DrawMode"/> を変える（送るのは <see cref="SceneViewOptions"/>）。</summary>
    public DrawMode SelectedDrawMode
    {
        get => _options.DrawMode;
        set => _options.DrawMode = value;
    }

    /// <summary>選んだデバッグ表示。選んだら <see cref="SceneViewOptions.DebugViewMode"/> を変える。ランタイムから届いた値でも直る（送り返さない）。</summary>
    public DebugViewMode SelectedDebugViewMode
    {
        get => _options.DebugViewMode;
        set => _options.DebugViewMode = value;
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
