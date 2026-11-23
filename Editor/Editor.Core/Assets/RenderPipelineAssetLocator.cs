namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Inspector と同期が使う Render Pipeline Asset を探す（FR-INS-09）。<c>Assets/Settings/</c> の <c>.renderpipeline</c> の、
/// ファイル名の大文字小文字を無視した序数順の先頭（ランタイムの選び方と同じ）。無ければ既定の名前で、既定の値のファイル、
/// その <c>.meta</c>、空の <c>DefaultVolumeProfile.volumeprofile</c>（と <c>.meta</c>）を書き、参照を入れる（D-DOC-121）。
/// </summary>
public static class RenderPipelineAssetLocator
{
    public const string Extension = ".renderpipeline";

    public const string SettingsFolder = "Assets/Settings";

    public const string DefaultFileName = "DefaultPipeline.renderpipeline";

    public const string DefaultProfileFileName = "DefaultVolumeProfile.volumeprofile";

    private const long MainObjectFileId = 11400000;

    private const string EmptyProfileYaml =
        "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n  serializedVersion: 1\n  m_TypeName: \"VolumeProfile\"\n  components: []\n";

    /// <summary>先頭のファイルのパス。無ければ null。</summary>
    public static string? Find(string projectRoot)
    {
        return FindAll(projectRoot).FirstOrDefault();
    }

    /// <summary>すべての <c>.renderpipeline</c>（ファイル名の大文字小文字を無視した序数順）。</summary>
    public static IReadOnlyList<string> FindAll(string projectRoot)
    {
        var folder = Path.Combine(projectRoot, SettingsFolder);
        if (!Directory.Exists(folder))
        {
            return [];
        }
        return Directory.EnumerateFiles(folder, "*" + Extension, SearchOption.TopDirectoryOnly)
            .OrderBy(path => Path.GetFileName(path), StringComparer.OrdinalIgnoreCase)
            .ToList();
    }

    /// <summary>
    /// 先頭のファイルを読む。無ければ既定の名前で作ってから返す。複数あるときは、先頭を使い、<paramref name="warn"/> で警告を出す。
    /// </summary>
    /// <exception cref="RenderPipelineAssetException">ファイルが読めないとき。</exception>
    public static RenderPipelineAssetDocument LoadOrCreate(string projectRoot, Action<string>? warn = null)
    {
        var all = FindAll(projectRoot);
        if (all.Count > 1)
        {
            warn?.Invoke($"Render Pipeline Asset が複数ある（{all.Count} 個）。先頭の {Path.GetFileName(all[0])} を使う: "
                + string.Join(", ", all.Select(Path.GetFileName)));
        }
        if (all.Count > 0)
        {
            return RenderPipelineAssetSerializer.ReadFile(all[0]);
        }
        var folder = Path.Combine(projectRoot, SettingsFolder);
        Directory.CreateDirectory(folder);
        var profilePath = Path.Combine(folder, DefaultProfileFileName);
        var profileGuid = EnsureMeta(profilePath, () => File.WriteAllText(profilePath, EmptyProfileYaml, new System.Text.UTF8Encoding(false)));
        var values = new RenderPipelineAssetValues { DefaultVolumeProfile = new RenderPipelineAssetReference(MainObjectFileId, profileGuid) };
        var path = Path.Combine(folder, DefaultFileName);
        var document = new RenderPipelineAssetDocument(path, values);
        document.Save();
        EnsureMeta(path, null);
        return document;
    }

    /// <summary>ファイルと <c>.meta</c> が無ければ作り、<c>.meta</c> の GUID を返す。<paramref name="createFile"/> は、ファイルが無いときだけ呼ぶ。</summary>
    private static string EnsureMeta(string assetPath, Action? createFile)
    {
        if (createFile is not null && !File.Exists(assetPath))
        {
            createFile();
        }
        var metaPath = assetPath + MetaFile.MetaExtension;
        if (File.Exists(metaPath))
        {
            return MetaFile.Read(File.ReadAllText(metaPath)).Guid.ToString();
        }
        var meta = MetaFile.CreateFor(assetPath, AssetGuid.NewId())
            ?? throw new InvalidOperationException($".meta を作れない拡張子: {assetPath}");
        File.WriteAllText(metaPath, meta.Write(), new System.Text.UTF8Encoding(false));
        return meta.Guid.ToString();
    }
}
