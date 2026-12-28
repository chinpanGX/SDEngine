namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 会社名、製品名、版。不変。既定の値は、Runtime（C++ の <c>ProjectSettings</c>）と同じ表を持つ。
/// </summary>
public sealed record ProjectSettings
{
    public string CompanyName { get; init; } = "DefaultCompany";

    /// <summary>空なら、使う側が <see cref="ResolveProductName"/> でフォルダの名前にする。</summary>
    public string ProductName { get; init; } = "";

    public string Version { get; init; } = "0.1.0";

    public static ProjectSettings Default { get; } = new();

    /// <summary>プロジェクトのフォルダの名前。</summary>
    public static string DefaultProductName(string projectRoot)
    {
        return Path.GetFileName(Path.TrimEndingDirectorySeparator(Path.GetFullPath(projectRoot)));
    }

    /// <summary><see cref="ProductName"/>。空なら <see cref="DefaultProductName"/>。</summary>
    public string ResolveProductName(string projectRoot)
    {
        return ProductName.Length > 0 ? ProductName : DefaultProductName(projectRoot);
    }
}

/// <summary>
/// メモリ上の会社名、製品名、版（<c>Assets/Settings/ProjectSettings.asset</c>）。
/// 編集は <see cref="ProjectSettingsCommands"/> の Undo のコマンドで行う。
/// </summary>
public sealed class ProjectSettingsDocument(string? path = null, ProjectSettings? settings = null)
    : SettingsAssetDocument<ProjectSettings>(path, settings ?? ProjectSettings.Default)
{
    public ProjectSettings Settings => Value;

    private protected override string Label => "プロジェクトの設定";

    private protected override string Write()
    {
        return ProjectSettingsSerializer.Write(this);
    }
}
