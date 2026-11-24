namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>Color Curves の 8 本のカーブの決まり（FR-INS-10）。画面は 8 本を普通の Curve の行として並べる。</summary>
public static class ColorCurvesEditorViewModel
{
    public const string TypeName = "ColorCurves";

    /// <summary>端がつながるカーブの名前（Hue vs Hue、Hue vs Sat）。</summary>
    public static bool IsLoop(string fieldName) => fieldName is "hueVsHue" or "hueVsSat";
}
