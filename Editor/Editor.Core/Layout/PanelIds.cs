namespace SDEngine.Editor.Core.Layout;

/// <summary>
/// 7 つのパネルの ContentId。XAML、既定レイアウトの XML、テストで同じ名前を使う。
/// </summary>
public static class PanelIds
{
    public const string Hierarchy = "Hierarchy";
    public const string Scene = "Scene";
    public const string Game = "Game";
    public const string Inspector = "Inspector";
    public const string Project = "Project";
    public const string Console = "Console";
    public const string RenderingDebugger = "RenderingDebugger";

    /// <summary>Lighting は既定レイアウトに入れず、Window メニューから開く。</summary>
    public const string Lighting = "Lighting";

    /// <summary>Audio Mixer は既定レイアウトに入れず、Window メニューから開く。</summary>
    public const string AudioMixer = "AudioMixer";

    /// <summary>Animator は既定レイアウトに入れず、Window メニューから開く。</summary>
    public const string Animator = "Animator";

    /// <summary>7 つのパネルすべて。</summary>
    public static IReadOnlyList<string> All { get; } =
    [
        Hierarchy, Scene, Game, Inspector, Project, Console, RenderingDebugger,
    ];
}
