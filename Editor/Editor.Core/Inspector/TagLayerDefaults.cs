namespace SDEngine.Editor.Core.Inspector;

/// <summary>Layer の番号と名前（0〜31 の番号の 1 つ）。</summary>
public sealed record LayerOption(int Index, string Name);

/// <summary>
/// Tag の固定の一覧と、名前を変えられない組み込みの Layer。
/// プロジェクトで名前を付けた Layer も含む一覧は、<see cref="LayerNames"/>。
/// </summary>
public static class TagLayerDefaults
{
    public static IReadOnlyList<string> Tags { get; } =
        ["Untagged", "Respawn", "Finish", "EditorOnly", "MainCamera", "Player", "GameController"];

    /// <summary>組み込みの 5 つだけ（ほかの番号は、プロジェクトで名前を付けられる）。</summary>
    public static IReadOnlyList<LayerOption> NamedLayers { get; } =
    [
        new(0, "Default"),
        new(1, "TransparentFX"),
        new(2, "Ignore Raycast"),
        new(4, "Water"),
        new(5, "UI"),
    ];
}
