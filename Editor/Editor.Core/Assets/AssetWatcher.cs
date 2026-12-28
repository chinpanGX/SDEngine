namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// <c>Assets/</c> の追加、変更、削除を監視し、GUID の表（<see cref="AssetDatabase"/>、<c>.meta</c> を含む）と Project の一覧に反映する。
/// エディタが監視するのは、ドキュメント（シーン、Profile、Material）と <c>.meta</c> と一覧。
/// ソースのアセット（テクスチャ、glTF、HLSL）はランタイムが監視する。
/// エディタが自分で書いたファイル（<see cref="OwnWriteLedger"/> に控えたもの、<c>.tmp</c> の一時ファイル）の変更は無視する。
/// 外部の変更は、表を作り直してから、<see cref="FileChanged"/> で 1 件ずつ、<see cref="AssetsChanged"/> で 1 回、受け手に渡す。
/// UI スレッドだけで使う（<see cref="IFileChangeSource.Changed"/> が UI スレッドで呼ぶ）。
/// </summary>
public sealed class AssetWatcher : IDisposable
{
    private const string TemporaryExtension = ".tmp";

    private readonly AssetDatabase _database;
    private readonly IFileChangeSource _source;
    private readonly OwnWriteLedger _ledger;

    /// <param name="database">反映先の GUID の表。</param>
    /// <param name="source">変更の元。</param>
    /// <param name="ledger">自分で書いたファイルの控え。無いときは作る（控えは、呼び出し側が書いたあとに <see cref="OwnWriteLedger.Record"/> で足す）。</param>
    public AssetWatcher(AssetDatabase database, IFileChangeSource source, OwnWriteLedger? ledger = null)
    {
        _database = database;
        _source = source;
        _ledger = ledger ?? new OwnWriteLedger();
        _database.FileWritten += _ledger.Record;
        _source.Changed += OnChanged;
    }

    /// <summary>自分で書いたファイルの控え。</summary>
    public OwnWriteLedger Ledger => _ledger;

    /// <summary>
    /// 外部の変更 1 件。表を作り直したあとに、変更の順に呼ぶ（Profile の読み直しなどの受け手）。
    /// 一覧の更新は <see cref="AssetsChanged"/> を使う。
    /// </summary>
    public event Action<AssetFileChange>? FileChanged;

    /// <summary>外部のファイルやフォルダの追加、削除、移動があって、表を作り直したとき（1 つの束に 1 回）。Project の一覧を読み直す。</summary>
    public event EventHandler? AssetsChanged;

    /// <summary>これまでに作り直した回数（テスト用）。</summary>
    public int RefreshCount { get; private set; }

    public void Dispose()
    {
        _source.Changed -= OnChanged;
        _database.FileWritten -= _ledger.Record;
    }

    private void OnChanged(IReadOnlyList<FileChange> batch)
    {
        var external = new List<AssetFileChange>();
        var structural = false;
        var tableMayChange = false;
        foreach (var change in batch)
        {
            if (ToRelative(change.FullPath) is not { } relative || relative.EndsWith(TemporaryExtension, StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }
            // サブフォルダの更新時刻の変化は、中の追加や削除が別に届くので見ない。見ると、自分で書いたファイルでも一覧を読み直し、名前の編集が消える。
            // 根のフォルダの変更は、監視があふれた知らせなので、全体を読み直す。
            if (change.Kind == FileChangeKind.Changed && relative != _database.AssetsFolder && Directory.Exists(change.FullPath))
            {
                continue;
            }
            // 置き換えの保存（一時ファイルからの移動）は、同じパスの削除と追加で届く。
            // 削除で控えを捨てると、続く追加が外部の変更になる。そのため、中身が控えと同じなら削除も無視する。
            if (_ledger.IsOwnWrite(change.FullPath))
            {
                continue;
            }
            if (change.Kind == FileChangeKind.Deleted)
            {
                _ledger.Forget(change.FullPath);
            }

            var item = new AssetFileChange(relative, change.Kind);
            if (external.Contains(item))
            {
                continue;
            }
            external.Add(item);
            // 追加、削除、移動は、ファイルでもフォルダでも一覧が変わる。中身だけの変更は、表に関わる対象（.meta、アセット）だけ表を作り直す。
            var isStructural = change.Kind != FileChangeKind.Changed || Directory.Exists(change.FullPath);
            structural |= isStructural;
            tableMayChange |= isStructural || relative.EndsWith(MetaFile.MetaExtension, StringComparison.OrdinalIgnoreCase) || MetaFile.IsSupported(relative);
        }
        if (external.Count == 0)
        {
            return;
        }

        if (tableMayChange)
        {
            _database.Refresh();
            RefreshCount++;
        }
        foreach (var change in external)
        {
            FileChanged?.Invoke(change);
        }
        if (structural)
        {
            AssetsChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    private string? ToRelative(string fullPath)
    {
        var relative = Path.GetRelativePath(_database.Root, fullPath).Replace(Path.DirectorySeparatorChar, '/');
        return relative.StartsWith("..", StringComparison.Ordinal) || Path.IsPathRooted(relative) ? null : relative;
    }
}
