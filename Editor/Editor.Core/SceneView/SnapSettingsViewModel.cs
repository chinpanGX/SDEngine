using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// グリッドスナップの刻み（FR-PLC-04、Q-PLC-02）。ツールバーの Snap の小さな画面（移動、回転、拡大の 3 つの数値欄）に結ぶ。
/// 刻みを変えたら <see cref="SceneViewOptions.Snap"/> を変える（送るのは <see cref="SceneViewOptions"/>。今の値をすべて載せた
/// <c>SetViewOptions</c>）。刻みはエディタの表示の状態で、シーンのデータではない。次の起動には引き継がない（毎回既定値から始める）。
/// 0 以下と数値でない値は受けつけず、表示を今の値に戻させる（ImGuizmo は 0 以下の刻みではスナップしないため）。
/// </summary>
public sealed class SnapSettingsViewModel : ObservableObject
{
    private readonly SceneViewOptions _options;

    public SnapSettingsViewModel(SceneViewOptions options)
    {
        ArgumentNullException.ThrowIfNull(options);
        _options = options;
        options.Changed += () =>
        {
            OnPropertyChanged(nameof(MoveStep));
            OnPropertyChanged(nameof(RotateStep));
            OnPropertyChanged(nameof(ScaleStep));
        };
    }

    /// <summary>移動の刻み（メートル）。既定 0.25。</summary>
    public float MoveStep
    {
        get => _options.Snap.Move;
        set => Apply(value, nameof(MoveStep), step => _options.Snap with { Move = step });
    }

    /// <summary>回転の刻み（度）。既定 15。</summary>
    public float RotateStep
    {
        get => _options.Snap.Rotate;
        set => Apply(value, nameof(RotateStep), step => _options.Snap with { Rotate = step });
    }

    /// <summary>拡大の刻み（倍率）。既定 0.1。</summary>
    public float ScaleStep
    {
        get => _options.Snap.Scale;
        set => Apply(value, nameof(ScaleStep), step => _options.Snap with { Scale = step });
    }

    private void Apply(float value, string property, Func<float, ViewSnap> make)
    {
        if (!float.IsFinite(value) || value <= 0f)
        {
            // 受けつけない入力は捨て、数値欄の表示を今の値に戻す。
            OnPropertyChanged(property);
            return;
        }
        _options.Snap = make(value);
        OnPropertyChanged(property);
    }
}
