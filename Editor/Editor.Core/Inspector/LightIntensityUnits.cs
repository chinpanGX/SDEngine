namespace SDEngine.Editor.Core.Inspector;

/// <summary>Light の Intensity の単位の表（Type ごと。D-EDT-17 の (6)）。</summary>
public static class LightIntensityUnits
{
    /// <summary>表を使うコンポーネントの型名。</summary>
    internal const string LightType = "Light";

    /// <summary>Type（enum）のフィールド名。</summary>
    internal const string TypeField = "type";

    /// <summary>単位を付けるフィールド名。</summary>
    internal const string IntensityField = "intensity";

    /// <summary>Light の Type（enum の名前）の単位。Directional は lux、Point と Spot は lm。表に無い Type は空。</summary>
    public static string For(string lightType)
    {
        return lightType switch
        {
            "Directional" => "lux",
            "Point" or "Spot" => "lm",
            _ => string.Empty,
        };
    }
}
