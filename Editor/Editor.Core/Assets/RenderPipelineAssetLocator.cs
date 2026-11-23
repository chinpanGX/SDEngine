namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Inspector と同期が使う Render Pipeline Asset を探す（FR-INS-09）。<c>Assets/Settings/</c> の <c>.renderpipeline</c> の、
/// ファイル名の大文字小文字を無視した序数順の先頭（ランタイムの選び方と同じ）。無ければ既定の名前で、既定の値のファイルを書く。
/// </summary>
public static class RenderPipelineAssetLocator
{
    public const string Extension = ".renderpipeline";

    public const string SettingsFolder = "Assets/Settings";

    public const string DefaultFileName = "DefaultPipeline.renderpipeline";

    /// <summary>先頭のファイルのパス。無ければ null。</summary>
    public static string? Find(string projectRoot)
    {
        var folder = Path.Combine(projectRoot, SettingsFolder);
        if (!Directory.Exists(folder))
        {
            return null;
        }
        return Directory.EnumerateFiles(folder, "*" + Extension, SearchOption.TopDirectoryOnly)
            .OrderBy(path => Path.GetFileName(path), StringComparer.OrdinalIgnoreCase)
            .FirstOrDefault();
    }

    /// <summary>先頭のファイルを読む。無ければ既定の名前で書いてから返す。</summary>
    /// <exception cref="RenderPipelineAssetException">ファイルが読めないとき。</exception>
    public static RenderPipelineAssetDocument LoadOrCreate(string projectRoot)
    {
        if (Find(projectRoot) is { } path)
        {
            return RenderPipelineAssetSerializer.ReadFile(path);
        }
        var document = new RenderPipelineAssetDocument(Path.Combine(projectRoot, SettingsFolder, DefaultFileName));
        document.Save();
        return document;
    }
}
