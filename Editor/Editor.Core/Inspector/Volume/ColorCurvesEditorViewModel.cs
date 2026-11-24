using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Color Curves 専用の編集画面（FR-INS-10）。8 本のカーブ（Master、Red、Green、Blue、Hue vs Hue、Hue vs Sat、Sat vs Sat、Lum vs Sat）から
/// 1 本を選んで、<see cref="Selected"/> の <see cref="CurveEditorViewModel"/> で編集する。
/// </summary>
public sealed class ColorCurvesEditorViewModel : ObservableObject
{
    public const string TypeName = "ColorCurves";
    private CurveEditorViewModel _selected;

    internal ColorCurvesEditorViewModel(IEnumerable<CurveEditorViewModel> curves)
    {
        Curves = [.. curves];
        _selected = Curves[0];
    }

    /// <summary>8 本のカーブ（型情報の順）。</summary>
    public IReadOnlyList<CurveEditorViewModel> Curves { get; }

    public CurveEditorViewModel Selected
    {
        get => _selected;
        set => SetProperty(ref _selected, value);
    }

    /// <summary>端がつながるカーブの名前（Hue vs Hue、Hue vs Sat）。</summary>
    public static bool IsLoop(string fieldName) => fieldName is "hueVsHue" or "hueVsSat";
}
