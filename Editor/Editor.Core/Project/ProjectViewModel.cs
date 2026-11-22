using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Project;

/// <summary>
/// Project パネルの ViewModel（FR-PRJ-01）。<c>Assets/</c>（D-AST-05）のフォルダツリー、選んだフォルダの中身、パンくず。
/// エディタだけで動き、ランタイムの接続には依存しない（ランタイム停止中も一覧は動く。26_Project 3.5 節）。
/// 一覧は、フォルダを開いたとき（移ったとき）に読む。外部の変更の自動の反映は、ファイル監視（FR-PRJ-03）が <see cref="Refresh"/> を呼ぶ。
/// パネルの ViewModel として登録され（FR-EDT-11）、引数の無いコンストラクタでは空の Project になる。
/// 窓が <see cref="IAssetFileSystem"/> につないだものを、PanelCatalog の ViewModelProvider で渡す。UI スレッドだけで使う。
/// </summary>
[EditorPanel(PanelIds.Project, "Project")]
public sealed partial class ProjectViewModel : ObservableObject
{
    /// <summary>リポジトリの直下にある、アセットのフォルダ（D-AST-05）。</summary>
    public const string DefaultRoot = "Assets";

    private readonly IAssetFileSystem _fileSystem;
    private readonly Dictionary<string, FolderNodeViewModel> _nodes = new(StringComparer.Ordinal);

    [ObservableProperty]
    private FolderNodeViewModel? _selectedFolder;

    public ProjectViewModel()
        : this(new EmptyAssetFileSystem())
    {
    }

    /// <param name="fileSystem">フォルダとファイルの列挙の窓口。</param>
    /// <param name="root">ツリーの根（リポジトリの直下からの相対パス）。</param>
    public ProjectViewModel(IAssetFileSystem fileSystem, string root = DefaultRoot)
    {
        ArgumentNullException.ThrowIfNull(fileSystem);
        _fileSystem = fileSystem;
        Root = root;
        NavigateCommand = new RelayCommand<string>(Navigate);
        Refresh();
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
        var keep = SelectedFolder?.RelativePath;
        var expanded = _nodes.Values.Where(node => node.IsExpanded).Select(node => node.RelativePath).ToHashSet(StringComparer.Ordinal);
        _nodes.Clear();
        Folders.Clear();
        if (_fileSystem.FolderExists(Root))
        {
            var rootNode = BuildNode(Root, expanded);
            rootNode.IsExpanded = true;
            Folders.Add(rootNode);
        }
        SelectFolder(keep is not null && _nodes.ContainsKey(keep) ? keep : Root);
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

    // フォルダは、ダブルクリックで移る（Unity と同じ）。アセットを開く動作は、それぞれの要件（Inspector、シーンの読み込みなど）が足す。
    private void OpenItem(AssetItemViewModel item)
    {
        if (item.IsFolder)
        {
            Navigate(item.RelativePath);
        }
    }

    private sealed class EmptyAssetFileSystem : IAssetFileSystem
    {
        public bool FolderExists(string folder) => false;

        public IReadOnlyList<string> GetSubfolders(string folder) => [];

        public IReadOnlyList<string> GetFiles(string folder) => [];
    }
}
