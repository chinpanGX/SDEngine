namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>色の決め方を選べる行。</summary>
public sealed class MinMaxGradientRowViewModel : MinMaxRowViewModel
{
    private static readonly Dictionary<string, string[]> FieldsByMode = new()
    {
        ["Color"] = ["maxColor"],
        ["Gradient"] = ["maxGradient"],
        ["TwoColors"] = ["minColor", "maxColor"],
        ["TwoGradients"] = ["minGradient", "maxGradient"],
        ["RandomColor"] = ["maxGradient"],
    };

    internal MinMaxGradientRowViewModel(FieldViewModel field) : base(field, FieldsByMode)
    {
    }
}
