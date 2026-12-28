namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>数の決め方を選べる行。曲線は 0〜1 で編集し、<c>scalar</c> を倍率として掛ける。</summary>
public sealed class MinMaxCurveRowViewModel : MinMaxRowViewModel
{
    private static readonly Dictionary<string, string[]> FieldsByMode = new()
    {
        ["Constant"] = ["scalar"],
        ["Curve"] = ["scalar", "maxCurve"],
        ["TwoConstants"] = ["minScalar", "scalar"],
        ["TwoCurves"] = ["scalar", "minCurve", "maxCurve"],
    };

    internal MinMaxCurveRowViewModel(FieldViewModel field) : base(field, FieldsByMode)
    {
    }
}
