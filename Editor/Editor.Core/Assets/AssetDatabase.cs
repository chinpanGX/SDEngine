using SDEngine.Editor.Core.Logging;

namespace SDEngine.Editor.Core.Assets;

/// <summary>アセットの移動とリネームの結果。失敗のときは何も動かしていない。</summary>
/// <param name="Succeeded">成功したか。</param>
/// <param name="NewPath">動かしたあとのパス（プロジェクトの根からの「/」区切り）。失敗のとき null。</param>
/// <param name="Message">失敗の理由（Console に出す警告の本文）。成功のとき null。</param>
public readonly record struct AssetOperationResult(bool Succeeded, string? NewPath, string? Message)
{
    public static AssetOperationResult Success(string newPath) => new(true, newPath, null);

    public static AssetOperationResult Failure(string message) => new(false, null, message);
}

/// <summary>
/// <c>Assets/</c> を走査して、GUID とパスの表を作る。<c>.meta</c> が無い対象のファイルには、
/// 新しい GUID で <c>.meta</c> を作る。<c>.meta</c> ごとコピーされて GUID が重なったら、あとから見つけた方に新しい GUID を振り直し、
/// Console に警告を出す。<see cref="Move"/> と <see cref="Rename"/> は <c>.meta</c> も一緒に動かすので、GUID は変わらない。
/// 外部で <c>.meta</c> を置き去りにして動かしたファイルは、走査し直すと、削除と新規として扱う（古い GUID は表から消え、
/// 新しい場所に新しい GUID の <c>.meta</c> ができる。Unity と同じ）。置き去りの <c>.meta</c> は消さない（外部の操作の途中かもしれないため）。
/// パスは、プロジェクトの根からの「/」区切りの相対パス（例: <c>Assets/Profiles/Sky.volumeprofile</c>）。UI スレッドだけで使う。
/// </summary>
public sealed class AssetDatabase
{
    private readonly string _root;
    private readonly LogStore? _logs;
    private readonly Dictionary<AssetGuid, string> _pathByGuid = [];
    private readonly Dictionary<string, AssetGuid> _guidByPath = new(StringComparer.OrdinalIgnoreCase);

    /// <param name="projectRoot">プロジェクトの根（<c>Assets/</c> の親）の絶対パス。</param>
    /// <param name="logs">警告の出し先。無いときは出さない。</param>
    /// <param name="assetsFolder">走査するフォルダ（根からの相対パス）。</param>
    public AssetDatabase(string projectRoot, LogStore? logs = null, string assetsFolder = "Assets")
    {
        _root = Path.GetFullPath(projectRoot);
        _logs = logs;
        AssetsFolder = assetsFolder;
    }

    /// <summary>プロジェクトの根（絶対パス）。</summary>
    public string Root => _root;

    public string AssetsFolder { get; }

    /// <summary>このクラスが <c>.meta</c> を書いたとき（絶対パス）。ファイル監視が、自分の書き込みを無視するための控えに使う。</summary>
    public event Action<string>? FileWritten;

    /// <summary>
    /// <see cref="Rename"/> か <see cref="Move"/> が、ファイルかフォルダを動かしたとき。表を作り直したあとに出す。
    /// 引数は、元と先の、プロジェクトの根からの相対パス。エディタの外での移動では出ない。
    /// </summary>
    public event Action<string, string>? Moved;

    /// <summary><see cref="Refresh"/> が表を作り終えたとき。シーンの移動と名前の変更でも呼ぶ。</summary>
    public event Action? Refreshed;

    /// <summary>表にある、アセットの数。</summary>
    public int Count => _pathByGuid.Count;

    /// <summary>表にあるアセットのパス。</summary>
    public IEnumerable<string> Paths => _guidByPath.Keys;

    public bool TryGetPath(AssetGuid guid, out string path)
    {
        return _pathByGuid.TryGetValue(guid, out path!);
    }

    public bool TryGetGuid(string path, out AssetGuid guid)
    {
        return _guidByPath.TryGetValue(Normalize(path), out guid);
    }

    /// <summary>
    /// 参照の値（GUID の文字列か、パスで保存した古い値）を、パスにする。GUID が表に無いときは null（「見つからない」として扱う）。
    /// パスはそのまま（書き方だけそろえて）返す。
    /// </summary>
    public string? ResolvePath(string value)
    {
        if (AssetGuid.TryParse(value.Trim(), out var guid))
        {
            return _pathByGuid.TryGetValue(guid, out var path) ? path : null;
        }
        return Normalize(value);
    }

    /// <summary>
    /// アセットの <c>.meta</c> にあるサブアセットの表（名前、種類、<c>fileID</c>。インポータが書く）。
    /// <c>.meta</c> が無い、読めない、表が無いときは空（警告は <see cref="Refresh"/> が出すので、ここでは出さない）。
    /// </summary>
    public IReadOnlyList<MetaSubAsset> GetSubAssets(string path)
    {
        // Audio Mixer のグループは、.meta ではなくファイルの中にある。
        if (path.EndsWith(".mixer", StringComparison.OrdinalIgnoreCase))
        {
            var mixerPath = FullPath(path);
            try
            {
                return File.Exists(mixerPath) ? AudioMixerSerializer.ReadGroups(File.ReadAllText(mixerPath)) : [];
            }
            catch (Exception exception) when (exception is AudioMixerException or IOException or UnauthorizedAccessException)
            {
                return [];
            }
        }
        var metaPath = FullPath(path + MetaFile.MetaExtension);
        try
        {
            return File.Exists(metaPath) ? MetaFile.Read(File.ReadAllText(metaPath)).SubAssets : [];
        }
        catch (Exception exception) when (exception is MetaFileException or IOException or UnauthorizedAccessException)
        {
            return [];
        }
    }

    /// <summary>
    /// アセットの <c>.meta</c> の <c>mainObjectFileID</c>（<c>.mat</c> の 2100000 など。NativeFormatImporter が書く）。
    /// <c>.meta</c> が無い、読めない、値が無いときは null。
    /// </summary>
    public long? GetMainObjectFileId(string path)
    {
        var metaPath = FullPath(path + MetaFile.MetaExtension);
        try
        {
            return File.Exists(metaPath) ? MetaFile.Read(File.ReadAllText(metaPath)).MainObjectFileId : null;
        }
        catch (Exception exception) when (exception is MetaFileException or IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    /// <summary>パスの書き方をそろえる（前後の空白を取り、<c>\</c> を <c>/</c> にする）。</summary>
    public static string Normalize(string path)
    {
        return path.Trim().Replace('\\', '/');
    }

    /// <summary>
    /// <paramref name="path"/> が <paramref name="root"/> と同じか、その下か。区切りの違いと、大文字と小文字の違いは区別しない。
    /// 片方だけが絶対パスのときは比べられない。
    /// </summary>
    public static bool IsSameOrUnder(string path, string root)
    {
        var child = Normalize(path).TrimEnd('/');
        var parent = Normalize(root).TrimEnd('/');
        return child.Equals(parent, StringComparison.OrdinalIgnoreCase) || child.StartsWith(parent + "/", StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>ファイルの場所（絶対パス）。</summary>
    public string FullPath(string path)
    {
        return Path.GetFullPath(Path.Combine(_root, Normalize(path)));
    }

    /// <summary>
    /// <c>Assets/</c> を走査して、表を作り直す。<c>.meta</c> が無い対象のファイルには作る。読めない <c>.meta</c> は、
    /// 警告を出し、そのアセットを表に載せない（利用者が直すかもしれないので、上書きしない）。
    /// </summary>
    public void Refresh()
    {
        _pathByGuid.Clear();
        _guidByPath.Clear();

        var folder = FullPath(AssetsFolder);
        if (!Directory.Exists(folder))
        {
            Refreshed?.Invoke();
            return;
        }

        var assets = new List<string>();
        try
        {
            foreach (var file in Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories))
            {
                var relative = Path.GetRelativePath(_root, file).Replace(Path.DirectorySeparatorChar, '/');
                if (MetaFile.IsSupported(relative))
                {
                    assets.Add(relative);
                }
            }
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            Warn($"{AssetsFolder} を走査できません: {exception.Message}");
        }

        // 重なったときに「あとから見つけた方」を決めるため、順番を固定する。
        assets.Sort(StringComparer.OrdinalIgnoreCase);
        foreach (var asset in assets)
        {
            Register(asset);
        }
        Refreshed?.Invoke();
    }

    /// <summary>
    /// 新しくできたアセットを表に載せる（<c>.meta</c> が無ければ作る。Project の Create が使う）。対象の拡張子でなければ何もしない。
    /// </summary>
    public void Track(string path)
    {
        var asset = Normalize(path);
        if (MetaFile.IsSupported(asset))
        {
            Register(asset);
        }
    }

    private void Register(string asset)
    {
        var metaPath = FullPath(asset + MetaFile.MetaExtension);
        try
        {
            MetaFile meta;
            if (File.Exists(metaPath))
            {
                meta = MetaFile.Read(File.ReadAllText(metaPath));
            }
            else
            {
                meta = MetaFile.CreateFor(asset, AssetGuid.NewId())!;
                WriteMeta(metaPath, meta);
            }

            if (meta.InvalidSubAssetCount > 0)
            {
                Warn($"{asset}{MetaFile.MetaExtension} の subAssets に、type、name、fileID が揃っていない要素が {meta.InvalidSubAssetCount} 個あります（飛ばしました。ランタイムはこの .meta を読めないものとして扱います）");
            }

            // 決まった場所の設定のアセットを 2 回作ると、載っているファイルをもう一度載せる。それは重なりではない。
            if (_pathByGuid.TryGetValue(meta.Guid, out var first) && !first.Equals(asset, StringComparison.OrdinalIgnoreCase))
            {
                var renewed = meta.WithGuid(AssetGuid.NewId());
                WriteMeta(metaPath, renewed);
                Warn($"GUID が重なっていたので、{asset} に新しい GUID を振り直しました（{first} と同じ GUID でした）");
                meta = renewed;
            }

            _pathByGuid[meta.Guid] = asset;
            _guidByPath[asset] = meta.Guid;
        }
        catch (MetaFileException exception)
        {
            Warn($"{asset}{MetaFile.MetaExtension} を読めません（このアセットは GUID の表に載せません）: {exception.Message}");
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            Warn($"{asset}{MetaFile.MetaExtension} を読み書きできません: {exception.Message}");
        }
    }

    private void WriteMeta(string path, MetaFile meta)
    {
        File.WriteAllText(path, meta.Write(), new System.Text.UTF8Encoding(false));
        FileWritten?.Invoke(path);
    }

    /// <summary>
    /// ファイルかフォルダを、別のフォルダの中へ動かす。<c>.meta</c> も一緒に動かす。行き先に同じ名前があるとき、
    /// 根の <c>Assets</c> フォルダや、フォルダを自分の中へ動かすときは、何も動かさずに失敗を返す。
    /// </summary>
    public AssetOperationResult Move(string path, string destinationFolder)
    {
        var source = Normalize(path);
        var folder = Normalize(destinationFolder).TrimEnd('/');
        var name = source[(source.LastIndexOf('/') + 1)..];
        return Relocate(source, folder + "/" + name);
    }

    /// <summary>
    /// 名前を変える。ファイルは、拡張子を除いた名前を渡す（拡張子は元のまま）。フォルダは、名前そのもの。
    /// 名前が空、使えない文字を含む、同じ名前がすでにあるときは、何も動かさずに失敗を返す。
    /// </summary>
    public AssetOperationResult Rename(string path, string newName)
    {
        var source = Normalize(path);
        var name = newName.Trim();
        if (name.Length == 0 || name is "." or ".." || name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
        {
            return AssetOperationResult.Failure($"{source} の名前を「{newName}」に変えられません（使えない名前です）");
        }
        var slash = source.LastIndexOf('/');
        var isFile = File.Exists(FullPath(source));
        var fileName = isFile ? name + Path.GetExtension(source) : name;
        return Relocate(source, source[..(slash + 1)] + fileName);
    }

    private AssetOperationResult Relocate(string source, string destination)
    {
        var assets = AssetsFolder;
        var isFile = File.Exists(FullPath(source));
        if (!isFile && !Directory.Exists(FullPath(source)))
        {
            return AssetOperationResult.Failure($"{source} がありません");
        }
        if (source.Equals(assets, StringComparison.OrdinalIgnoreCase) || !source.StartsWith(assets + "/", StringComparison.OrdinalIgnoreCase)
            || !destination.StartsWith(assets + "/", StringComparison.OrdinalIgnoreCase))
        {
            return AssetOperationResult.Failure($"{source} を {destination} へ動かせません（{assets} の外、または {assets} そのものです）");
        }
        if (string.Equals(source, destination, StringComparison.Ordinal))
        {
            return AssetOperationResult.Success(destination);
        }
        if (!isFile && destination.StartsWith(source + "/", StringComparison.OrdinalIgnoreCase))
        {
            return AssetOperationResult.Failure($"フォルダ {source} を自分の中へは動かせません");
        }

        var from = FullPath(source);
        var to = FullPath(destination);
        var onlyCaseDiffers = string.Equals(from, to, StringComparison.OrdinalIgnoreCase);
        var destinationFolder = Path.GetDirectoryName(to)!;
        if (!Directory.Exists(destinationFolder))
        {
            return AssetOperationResult.Failure($"行き先のフォルダ {destination[..destination.LastIndexOf('/')]} がありません");
        }
        var fromMeta = from + MetaFile.MetaExtension;
        var toMeta = to + MetaFile.MetaExtension;
        var carriesMeta = isFile && File.Exists(fromMeta);
        if (!onlyCaseDiffers && (File.Exists(to) || Directory.Exists(to) || (carriesMeta && File.Exists(toMeta))))
        {
            return AssetOperationResult.Failure($"{source} を動かせません: 行き先 {destination} に同じ名前があります");
        }

        try
        {
            if (isFile)
            {
                File.Move(from, to);
                if (carriesMeta)
                {
                    File.Move(fromMeta, toMeta);
                }
            }
            else
            {
                Directory.Move(from, to);
            }
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return AssetOperationResult.Failure($"{source} を {destination} へ動かせません: {exception.Message}");
        }

        Refresh();
        Moved?.Invoke(source, destination);
        return AssetOperationResult.Success(destination);
    }

    private void Warn(string message)
    {
        _logs?.AddEditorEntry(LogLevel.Warning, message);
    }
}
