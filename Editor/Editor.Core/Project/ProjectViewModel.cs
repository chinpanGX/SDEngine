using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Project;

/// <summary>
/// Project パネルの ViewModel。<c>Assets/</c> のフォルダツリー、選んだフォルダの中身、パンくず。
/// エディタだけで動き、ランタイムの接続には依存しない（ランタイム停止中も一覧は動く）。
/// 一覧は、フォルダを開いたとき（移ったとき）に読む。外部の変更の自動の反映は、ファイル監視が <see cref="Refresh"/> を呼ぶ。
/// パネルの ViewModel として登録され、引数の無いコンストラクタでは空の Project になる。
/// 窓が <see cref="IAssetFileSystem"/> につないだものを、PanelCatalog の ViewModelProvider で渡す。UI スレッドだけで使う。
/// </summary>
[EditorPanel(PanelIds.Project, "Project")]
public sealed partial class ProjectViewModel : ObservableObject
{
    /// <summary>リポジトリの直下にある、アセットのフォルダ。</summary>
    public const string DefaultRoot = "Assets";

    /// <summary>アイコンの大きさの下の端（px）。この大きさでは、一覧の表示になる。</summary>
    public const double MinIconSize = 32;

    /// <summary>アイコンの大きさの上の端（px）。</summary>
    public const double MaxIconSize = 96;

    private readonly IAssetFileSystem _fileSystem;
    private readonly AssetDatabase? _database;
    private readonly LogStore? _logs;
    private readonly Dictionary<string, FolderNodeViewModel> _nodes = new(StringComparer.Ordinal);
    private string _searchText = string.Empty;
    private IReadOnlyList<string>? _allFiles;
    private readonly string? _settingsFile;
    private double _iconSize = ProjectViewSettings.DefaultIconSize;

    [ObservableProperty]
    private FolderNodeViewModel? _selectedFolder;

    public ProjectViewModel()
        : this(new EmptyAssetFileSystem())
    {
    }

    /// <param name="fileSystem">フォルダとファイルの列挙の窓口。</param>
    /// <param name="root">ツリーの根（リポジトリの直下からの相対パス）。</param>
    /// <param name="database">リネームと移動の窓口（<c>.meta</c> も一緒に動かす）。無いときは、リネームと移動は何もしない。</param>
    /// <param name="logs">行き先に同じ名前があるときなどの警告の出し先（Console）。</param>
    /// <param name="settingsFile">アイコンの大きさを覚えておくファイル（<c>Project.json</c>）。null なら読み書きしない。</param>
    public ProjectViewModel(
        IAssetFileSystem fileSystem, string root = DefaultRoot, AssetDatabase? database = null, LogStore? logs = null,
        string? settingsFile = null)
    {
        ArgumentNullException.ThrowIfNull(fileSystem);
        _fileSystem = fileSystem;
        _database = database;
        _logs = logs;
        _settingsFile = settingsFile;
        _iconSize = NormalizeIconSize(ProjectViewSettings.Load(settingsFile));
        Root = root;
        TypeFilters = [.. AssetTypeResolver.KnownTypes.Select(type => new AssetTypeFilterItem(type, this))];
        NavigateCommand = new RelayCommand<string>(Navigate);
        Refresh();
    }

    /// <summary>
    /// アセット一覧のアイコンの大きさ（px）。スライダーの値。1 px の整数に丸め、<see cref="MinIconSize"/>〜<see cref="MaxIconSize"/> に寄せて持つ。
    /// 変えたら、設定のファイルに書く。
    /// </summary>
    public double IconSize
    {
        get => _iconSize;
        set
        {
            var size = NormalizeIconSize(value);
            if (size == _iconSize)
            {
                return;
            }
            var wasListMode = IsListMode;
            _iconSize = size;
            OnPropertyChanged();
            if (wasListMode != IsListMode)
            {
                OnPropertyChanged(nameof(IsListMode));
            }
            ProjectViewSettings.Save(_settingsFile, size);
        }
    }

    /// <summary>1 行に 1 アセットの一覧で出すか。スライダーが左端（<see cref="MinIconSize"/>）のときだけ true。</summary>
    public bool IsListMode => _iconSize <= MinIconSize;

    private static double NormalizeIconSize(double value)
    {
        return double.IsNaN(value)
            ? ProjectViewSettings.DefaultIconSize
            : Math.Clamp(Math.Round(value, MidpointRounding.AwayFromZero), MinIconSize, MaxIconSize);
    }

    /// <summary>ツリーの根のパス（<c>Assets</c>）。</summary>
    public string Root { get; }

    /// <summary>フォルダツリー。根のフォルダ 1 つだけを持つ（根が無ければ空）。</summary>
    public ObservableCollection<FolderNodeViewModel> Folders { get; } = [];

    /// <summary>選んだフォルダの中身。子フォルダを先頭に並べ、そのあとにアセットを並べる。</summary>
    public ObservableCollection<AssetItemViewModel> Items { get; } = [];

    /// <summary>根から選んだフォルダまでの道すじ。</summary>
    public ObservableCollection<FolderNodeViewModel> Breadcrumbs { get; } = [];

    /// <summary>引数はフォルダの相対パス（パンくず、ツリー、一覧のダブルクリックが使う）。無いフォルダは何もしない。</summary>
    public IRelayCommand<string> NavigateCommand { get; }

    /// <summary>ツリーと一覧を、ディスクから読み直す。選んでいたフォルダが残っていれば、そのまま選ぶ。</summary>
    public void Refresh()
    {
        Rebuild(SelectedFolder?.RelativePath);
    }

    private void Rebuild(string? keep)
    {
        var expanded = _nodes.Values.Where(node => node.IsExpanded).Select(node => node.RelativePath).ToHashSet(StringComparer.Ordinal);
        _nodes.Clear();
        Folders.Clear();
        _allFiles = null;
        if (_fileSystem.FolderExists(Root))
        {
            var rootNode = BuildNode(Root, expanded);
            rootNode.IsExpanded = true;
            Folders.Add(rootNode);
        }
        SelectFolder(keep is not null && _nodes.ContainsKey(keep) ? keep : Root);
        if (IsSearching)
        {
            ApplySearch();   // 外部の変更や動かしたあとも、検索の結果を今のディスクに合わせる
        }
    }

    private FolderNodeViewModel BuildNode(string path, HashSet<string> expanded)
    {
        var node = new FolderNodeViewModel(path[(path.LastIndexOf('/') + 1)..], path) { IsExpanded = expanded.Contains(path), IsRoot = path == Root };
        _nodes[path] = node;
        foreach (var child in _fileSystem.GetSubfolders(path))
        {
            node.Children.Add(BuildNode(child, expanded));
        }
        return node;
    }

    private void Navigate(string? path)
    {
        if (path is not null && _nodes.ContainsKey(path))
        {
            SearchText = string.Empty;   // フォルダへ移ったら、検索は終わる
            SelectFolder(path);
        }
    }

    private void SelectFolder(string path)
    {
        if (!_nodes.TryGetValue(path, out var node))
        {
            SelectedFolder = null;
            Items.Clear();
            Breadcrumbs.Clear();
            return;
        }

        if (SelectedFolder is { } previous && previous != node)
        {
            previous.IsSelected = false;
        }
        SelectedFolder = node;
        node.IsSelected = true;   // ツリーの強調を、今いるフォルダに合わせる

        Breadcrumbs.Clear();
        var crumbs = new List<FolderNodeViewModel>();
        var current = path;
        while (_nodes.TryGetValue(current, out var crumb))
        {
            crumbs.Add(crumb);
            var slash = current.LastIndexOf('/');
            if (slash < 0)
            {
                break;
            }
            current = current[..slash];
        }
        crumbs.Reverse();
        foreach (var crumb in crumbs)
        {
            crumb.IsExpanded = true;   // 選んだフォルダの上は、ツリーで開く
            Breadcrumbs.Add(crumb);
        }

        Items.Clear();
        foreach (var folder in node.Children)
        {
            Items.Add(new AssetItemViewModel(folder.RelativePath, isFolder: true, OpenItem));
        }
        foreach (var file in _fileSystem.GetFiles(path))
        {
            Items.Add(new AssetItemViewModel(file, isFolder: false, OpenItem));
        }
    }

    /// <summary>
    /// 検索の文字。名前の語と <c>t:</c> の種類（<see cref="AssetSearchQuery"/>）。空でないときは <see cref="Items"/> を、
    /// フォルダをまたいだ検索結果にする。空に戻すと、選んでいるフォルダの中身に戻る。
    /// </summary>
    public string SearchText
    {
        get => _searchText;
        set
        {
            var text = value ?? string.Empty;
            if (_searchText == text)
            {
                return;
            }
            _searchText = text;
            OnPropertyChanged();
            OnPropertyChanged(nameof(IsSearching));
            foreach (var filter in TypeFilters)
            {
                filter.NotifySelectionChanged();
            }
            if (IsSearching)
            {
                ApplySearch();
            }
            else if (SelectedFolder is { } folder)
            {
                SelectFolder(folder.RelativePath);
            }
        }
    }

    /// <summary>型のフィルタの項目。並びは <see cref="AssetTypeResolver.KnownTypes"/> と同じで、増減しない。</summary>
    public IReadOnlyList<AssetTypeFilterItem> TypeFilters { get; }

    /// <summary>検索の結果を出している最中か（空白だけの文字は、検索にしない）。</summary>
    public bool IsSearching => !AssetSearchQuery.Parse(_searchText).IsEmpty;

    // 1 文字ごとに Assets/ を全部列挙し直さないよう、ファイルの一覧は覚えておく（Rebuild で捨てる）。.meta の表は t:Mesh のときだけ読む。
    private void ApplySearch()
    {
        var query = AssetSearchQuery.Parse(_searchText);
        _allFiles ??= AssetSearch.ListFiles(_fileSystem, Root);
        Items.Clear();
        foreach (var item in AssetSearch.Find(query, _allFiles, _database, OpenItem))
        {
            Items.Add(item);
        }
    }

    /// <summary>
    /// 一覧の 1 行から、ドラッグで運ぶ中身を作る。フォルダ、種類の無い行、GUID の表に無い行（表が無いときも）は null。
    /// </summary>
    public AssetDragData? CreateDragData(AssetItemViewModel item)
    {
        ArgumentNullException.ThrowIfNull(item);
        return _database is null ? null : AssetDragData.FromItem(item, _database);
    }

    /// <summary>作成（右クリック > Create、<c>+ Create</c>）の窓口。窓が、<see cref="AssetFactory"/> につないで渡す。無いときは何もしない。</summary>
    public CreateAssetViewModel? CreateAsset { get; set; }

    /// <summary>Prefab の作成の窓口。窓が、シーンと GUID の表につないで渡す。無いときは何もしない。</summary>
    public Prefab.PrefabCreator? PrefabCreator { get; set; }

    /// <summary>Hierarchy のエンティティを落としたとき。エンティティごとに Prefab を作り、一覧を読み直す。</summary>
    /// <param name="entities">Prefab にするエンティティ。</param>
    /// <param name="folder">作るフォルダ。null なら選んでいるフォルダ（検索中は、一覧に別々のフォルダの行が並ぶので、何もしない）。</param>
    public void CreatePrefabs(IReadOnlyList<Data.EntityId> entities, string? folder = null)
    {
        folder ??= IsSearching ? null : SelectedFolder?.RelativePath;
        if (folder is not null && PrefabCreator?.CreateFromEntities(entities, folder) is { Count: > 0 })
        {
            Refresh();
        }
    }

    /// <summary>Prefab の行か（Variant を作れるか）。</summary>
    public static bool IsPrefab(AssetItemViewModel? item)
    {
        return item is { IsFolder: false, SubAssetFileId: null } && Prefab.PrefabInstantiator.IsPrefabPath(item.RelativePath);
    }

    /// <summary>選んだ Prefab の Variant を、同じフォルダに「名前 Variant」で作り、一覧を読み直す。Prefab でない行は何もしない。</summary>
    public void CreatePrefabVariant(AssetItemViewModel? item)
    {
        if (IsPrefab(item) && PrefabCreator?.CreateVariant(
            item!.RelativePath, Path.ChangeExtension(item.RelativePath, null) + Prefab.PrefabCreator.VariantSuffix + ".prefab") is not null)
        {
            Refresh();
        }
    }

    /// <summary>削除の窓口。窓が、ごみ箱と確認につないで渡す。無いときは何もしない。</summary>
    public AssetDeleter? Deleter { get; set; }

    /// <summary>選んだ行のアセットとフォルダを削除する。サブアセットは親のファイルの一部なので、対象にしない。</summary>
    /// <returns>1 つでも消えて、一覧を読み直したか。</returns>
    public bool Delete(IEnumerable<AssetItemViewModel> items)
    {
        ArgumentNullException.ThrowIfNull(items);
        return DeletePaths([.. items.Where(item => item.SubAssetFileId is null).Select(item => item.RelativePath)]);
    }

    /// <summary>ツリーのフォルダを削除する。</summary>
    /// <returns>消えて、一覧を読み直したか。</returns>
    public bool DeleteFolder(FolderNodeViewModel? folder)
    {
        return folder is not null && DeletePaths([folder.RelativePath]);
    }

    private bool DeletePaths(IReadOnlyList<string> paths)
    {
        var selected = SelectedFolder?.RelativePath;
        if (paths.Count == 0 || Deleter?.Delete(paths) != true)
        {
            return false;
        }
        // 選んでいたフォルダが消えたら、残っている一番近い親を選ぶ。
        while (selected is not null && !_fileSystem.FolderExists(selected))
        {
            var slash = selected.LastIndexOf('/');
            selected = slash < 0 ? null : selected[..slash];
        }
        Rebuild(selected);
        return true;
    }

    /// <summary>そのパスのアセットの名前を、いま編集しているか。</summary>
    public bool IsRenaming(string path)
    {
        return RenamingItem is { } item && string.Equals(item.RelativePath, path, StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>作ったアセットのある一覧の行（Create の後に、選択と名前の編集に使う）。無いとき null。</summary>
    internal AssetItemViewModel? FindItem(string path)
    {
        return Items.FirstOrDefault(item => item.SubAssetFileId is null && string.Equals(item.RelativePath, path, StringComparison.OrdinalIgnoreCase));
    }

    /// <summary>ツリーの検索を終えて、フォルダの中身に戻す（Create のあと、作ったアセットを一覧に出すため）。</summary>
    internal void LeaveSearch()
    {
        SearchText = string.Empty;
    }

    /// <summary>名前をその場で編集している行。無いとき null。</summary>
    public AssetItemViewModel? RenamingItem { get; private set; }

    /// <summary>F2、右クリック > Rename。一覧の名前を、その場で編集する状態にする。根のフォルダは変えない。</summary>
    public void BeginRename(AssetItemViewModel item)
    {
        ArgumentNullException.ThrowIfNull(item);
        if (_database is null || item.RelativePath == Root || item.SubAssetFileId is not null)
        {
            return;
        }
        CancelRename();
        item.EditName = item.Name;
        item.IsRenaming = true;
        RenamingItem = item;
    }

    /// <summary>
    /// Enter。編集した名前で、ファイルと <c>.meta</c> を一緒にリネームする。名前が変わらない、同じ名前がある、使えない名前のときは、
    /// 何も動かさない（変わらないとき以外は Console に警告を出す）。編集の状態は、どの場合でも終わる。Undo の対象にしない。
    /// </summary>
    public void CommitRename()
    {
        if (RenamingItem is not { } item || _database is null)
        {
            return;
        }
        var newName = item.EditName;
        EndRename(item);
        if (newName.Trim() == item.Name)
        {
            return;
        }
        var result = _database.Rename(item.RelativePath, newName);
        if (!result.Succeeded)
        {
            Warn(result.Message!);
        }
        else if (result.NewPath != item.RelativePath)
        {
            Reselect([(item.RelativePath, result.NewPath!)]);
        }
    }

    /// <summary>Esc。編集をやめて、元の名前のままにする。</summary>
    public void CancelRename()
    {
        if (RenamingItem is { } item)
        {
            EndRename(item);
        }
    }

    private void EndRename(AssetItemViewModel item)
    {
        item.IsRenaming = false;
        RenamingItem = null;
    }

    /// <summary>
    /// アセットを、フォルダツリーか一覧のフォルダへドラッグして動かす。ファイルと <c>.meta</c> を一緒に動かし、行き先に同じ名前が
    /// あるものは動かさずに Console に警告を出す（ほかのものは動かす）。Undo の対象にしない。
    /// </summary>
    /// <param name="items">動かす行。</param>
    /// <param name="folder">行き先のフォルダ（リポジトリの直下からの相対パス）。</param>
    public void MoveTo(IEnumerable<AssetItemViewModel> items, string folder)
    {
        ArgumentNullException.ThrowIfNull(items);
        if (_database is null)
        {
            return;
        }
        var moved = new List<(string From, string To)>();
        foreach (var item in items.Where(row => row.SubAssetFileId is null).ToList())   // サブアセットは親と一緒に動くので、単独では動かさない
        {
            var result = _database.Move(item.RelativePath, folder);
            if (!result.Succeeded)
            {
                Warn(result.Message!);
            }
            else if (result.NewPath != item.RelativePath)
            {
                moved.Add((item.RelativePath, result.NewPath!));
            }
        }
        if (moved.Count > 0)
        {
            Reselect(moved);
        }
    }

    /// <summary>一覧の空いた所に落としたとき。選んでいるフォルダへ動かす。検索中は、一覧に別々のフォルダの行が並ぶので、何もしない。</summary>
    /// <param name="items">動かす行。</param>
    public void MoveToCurrentFolder(IEnumerable<AssetItemViewModel> items)
    {
        ArgumentNullException.ThrowIfNull(items);
        if (!IsSearching && SelectedFolder is { } current)
        {
            MoveTo(items, current.RelativePath);
        }
    }

    // 選んでいたフォルダが動いたときは、動いた先を選び直す（ツリーを作り直すと、古いパスは無くなるため）。
    private void Reselect(IReadOnlyList<(string From, string To)> moved)
    {
        var selected = SelectedFolder?.RelativePath;
        foreach (var (from, to) in moved)
        {
            if (selected is not null && (selected == from || selected.StartsWith(from + "/", StringComparison.Ordinal)))
            {
                selected = to + selected[from.Length..];
            }
        }
        Rebuild(selected);
    }

    private void Warn(string message)
    {
        _logs?.AddEditorEntry(LogLevel.Warning, message);
    }

    /// <summary>
    /// アセットを選ぶ共有。つなぐと、<c>.mat</c> のダブルクリックで Inspector に Material を出す。
    /// 一覧の 1 回のクリックでの選択状態は、あとの機能（Project の一覧の選択）が足す（それまではダブルクリックで開く）。
    /// </summary>
    public Selection.AssetSelectionService? AssetSelection { get; set; }

    /// <summary>
    /// 一覧で 1 つ選んだときに呼ぶ。音のアセットは、開く先が無いので、選んだだけで Inspector に出す。
    /// Animator Controller も、選んだだけで Animator のパネルに出す。
    /// ほかの種類は、ダブルクリックで出す形のまま。ただし、音を出しているあいだにほかの行を選んだら、音の選択は外す。
    /// 外さないと、ダブルクリックで開けない種類（Texture、モデルなど）を選んでも、試し聞きが止まらない。
    /// </summary>
    public void SelectItem(AssetItemViewModel? item)
    {
        if (item is null)
        {
            return;
        }
        if (item is { IsFolder: false, SubAssetFileId: null, AssetType: AssetTypeResolver.AudioClip or AssetTypeResolver.AnimatorController })
        {
            AssetSelection?.Select(item.RelativePath);
        }
        else if (AssetSelection?.Path is { } path && AssetTypeResolver.Resolve(path) == AssetTypeResolver.AudioClip)
        {
            AssetSelection.Clear();
        }
    }

    /// <summary>Prefab のダブルクリックで呼ぶ（Prefab Mode で開く）。引数はプロジェクトのパス。null のときは何もしない。</summary>
    public Action<string>? OpenPrefab { get; set; }

    /// <summary>シーンのダブルクリックで呼ぶ（保存の確認のあとに開く）。引数はプロジェクトのパス。null のときは何もしない。</summary>
    public Action<string>? OpenScene { get; set; }

    // フォルダは、ダブルクリックで移る（Unity と同じ）。アセットを開く動作は、それぞれの要件（Inspector、シーンの読み込みなど）が足す。シーンは選んだあとに開く。
    private void OpenItem(AssetItemViewModel item)
    {
        if (item.IsFolder)
        {
            Navigate(item.RelativePath);
        }
        else if (item.SubAssetFileId is null && OpenPrefab is not null && Prefab.PrefabInstantiator.IsPrefabPath(item.RelativePath))
        {
            OpenPrefab(item.RelativePath);
        }
        else if (item.SubAssetFileId is null && item.AssetType is AssetTypeResolver.Material or AssetTypeResolver.VolumeProfile or AssetTypeResolver.Scene)
        {
            AssetSelection?.Select(item.RelativePath);
            if (item.AssetType == AssetTypeResolver.Scene)
            {
                OpenScene?.Invoke(item.RelativePath);
            }
        }
        else if (item.SubAssetFileId is { } sub && item.AssetType == AssetTypeResolver.Material
            && sub.ParentPath.EndsWith(".vrm", StringComparison.OrdinalIgnoreCase) && _database is not null)
        {
            // VRM のマテリアルのサブアセット。番号は、.meta のサブアセットの中の Material の並び順（glTF の materials の順）。
            var index = _database.GetSubAssets(sub.ParentPath).Where(entry => entry.Type == AssetTypeResolver.Material).ToList()
                .FindIndex(entry => entry.FileId == sub.FileId);
            if (index >= 0)
            {
                AssetSelection?.SelectMaterial(sub.ParentPath, index);
            }
        }
    }

    private sealed class EmptyAssetFileSystem : IAssetFileSystem
    {
        public bool FolderExists(string folder) => false;

        public IReadOnlyList<string> GetSubfolders(string folder) => [];

        public IReadOnlyList<string> GetFiles(string folder) => [];
    }
}
