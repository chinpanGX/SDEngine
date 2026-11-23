namespace SDEngine.Editor.Core.Inspector;

/// <summary>Layer の番号と名前（0〜31 の番号の 1 つ）。</summary>
public sealed record LayerOption(int Index, string Name);

/// <summary>
/// Tag と Layer の固定の一覧（D-SCOPE-13、Q-PLC-04。25_Inspector 3.4 節）。
/// LayerMask の選び方（Nothing、Everything、Layer ごとのチェック）でも同じ表を使う。
/// </summary>
public static class TagLayerDefaults
{
    /// <summary>名前のない Layer を出すときの名前の前に付ける語。</summary>
    private const string UnnamedLayerPrefix = "Layer ";

    public static IReadOnlyList<string> Tags { get; } =
        ["Untagged", "Respawn", "Finish", "EditorOnly", "MainCamera", "Player", "GameController"];

    /// <summary>名前のある 5 つだけ（ほかの番号は空き）。</summary>
    public static IReadOnlyList<LayerOption> NamedLayers { get; } =
    [
        new(0, "Default"),
        new(1, "TransparentFX"),
        new(2, "Ignore Raycast"),
        new(4, "Water"),
        new(5, "UI"),
    ];

    /// <summary>番号の Layer。名前のない番号は「Layer 3」のように番号で表す。</summary>
    public static LayerOption LayerAt(int index)
    {
        return NamedLayers.FirstOrDefault(layer => layer.Index == index)
            ?? new LayerOption(index, UnnamedLayerPrefix + index);
    }
}