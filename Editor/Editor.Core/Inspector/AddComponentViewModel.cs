using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Add Component のポップアップの中身。一覧は型情報の <see cref="SchemaDocument.Components"/> だけから作る（手で書かない）。
/// 検索文字が空のときはカテゴリの一覧（<see cref="Categories"/>）、開いたカテゴリの中が <see cref="VisibleItems"/>。
/// 検索文字があるときは、表示名に含む項目を、カテゴリをまたいだ 1 つの一覧（<see cref="VisibleItems"/>）にする。
/// ポップアップを開くたびに作り直す（検索文字は空から始まる）。
/// </summary>
public sealed class AddComponentViewModel : ObservableObject, IDisposable
{
    private readonly SceneDocument _scene;
    private readonly SceneDocument? _running;
    private readonly EntityId _entity;
    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private string _searchText = string.Empty;
    private string? _openCategory;

    /// <param name="running">実行中の木。ここにある型も「追加済み」にする。ランタイムが断ると、全体の送り直しになるため。</param>
    public AddComponentViewModel(SceneDocument scene, EntityId entity, UndoStack undo, SchemaDocument schema, SceneDocument? running = null)
    {
        _running = running;
        _scene = scene;
        _entity = entity;
        _undo = undo;
        _schema = schema;

        var owned = OwnedTypes();
        AllItems =
        [
            .. schema.Components
                // EntityInfo は、エンティティの見出しの値で、追加するコンポーネントではない。
                .Where(component => component.TypeName != EntityInfoView.TypeName)
                .Select(component => new AddComponentItemViewModel(component.TypeName, component.Category, owned.Contains(component.TypeName)))
                .OrderBy(item => item.DisplayName, StringComparer.OrdinalIgnoreCase),
        ];
        Categories =
        [
            .. AllItems
                .GroupBy(item => item.Category)
                .OrderBy(group => group.Key, StringComparer.OrdinalIgnoreCase)
                .Select(group => new AddComponentCategoryViewModel(group.Key, [.. group])),
        ];
        AddCommand = new RelayCommand<AddComponentItemViewModel>(Add, item => item is { IsEnabled: true });
        _scene.Changed += OnSceneChanged;
        if (_running is not null)
        {
            _running.Changed += OnSceneChanged;
        }
    }

    /// <summary>すべての項目（表示名の順）。</summary>
    public IReadOnlyList<AddComponentItemViewModel> AllItems { get; }

    /// <summary>カテゴリの名前の順。カテゴリの中は表示名の順。</summary>
    public IReadOnlyList<AddComponentCategoryViewModel> Categories { get; }

    public string SearchText
    {
        get => _searchText;
        set
        {
            if (SetProperty(ref _searchText, value ?? string.Empty))
            {
                OnPropertyChanged(nameof(IsSearching));
                OnPropertyChanged(nameof(ShowsCategories));
                OnPropertyChanged(nameof(ShowsItems));
                OnPropertyChanged(nameof(ShowsBack));
                OnPropertyChanged(nameof(BackLabel));
                OnPropertyChanged(nameof(VisibleItems));
            }
        }
    }

    /// <summary>検索文字が空でない（一覧が、カテゴリをまたいだ 1 つの一覧になっている）。</summary>
    public bool IsSearching => _searchText.Length > 0;

    /// <summary>カテゴリの一覧を見せる（検索しておらず、カテゴリも開いていない）。</summary>
    public bool ShowsCategories => !IsSearching && _openCategory is null;

    /// <summary>項目の一覧（開いたカテゴリの中、または検索の結果）を見せる。<see cref="ShowsCategories"/> の逆。</summary>
    public bool ShowsItems => !ShowsCategories;

    /// <summary>「&lt; Rendering」の戻るボタンを見せる（カテゴリを開いていて、検索していない）。</summary>
    public bool ShowsBack => !IsSearching && _openCategory is not null;

    /// <summary>戻るボタンの文字（「&lt; Rendering」）。</summary>
    public string BackLabel => "< " + _openCategory;

    /// <summary>開いているカテゴリの名前（「&lt; Rendering」）。閉じているときは null。</summary>
    public string? OpenCategory
    {
        get => _openCategory;
        set
        {
            if (SetProperty(ref _openCategory, value))
            {
                OnPropertyChanged(nameof(ShowsCategories));
                OnPropertyChanged(nameof(ShowsItems));
                OnPropertyChanged(nameof(ShowsBack));
                OnPropertyChanged(nameof(BackLabel));
                OnPropertyChanged(nameof(VisibleItems));
            }
        }
    }

    /// <summary>
    /// 見せる項目。検索中は、表示名に検索文字を含むもの（大文字と小文字を区別しない。カテゴリをまたぐ）。
    /// 検索していないときは、開いているカテゴリの項目。どちらでもなければ空。
    /// </summary>
    public IReadOnlyList<AddComponentItemViewModel> VisibleItems
    {
        get
        {
            if (IsSearching)
            {
                return [.. AllItems.Where(item => item.DisplayName.Contains(_searchText, StringComparison.OrdinalIgnoreCase))];
            }
            return _openCategory is null
                ? []
                : Categories.FirstOrDefault(category => category.Name == _openCategory)?.Items ?? [];
        }
    }

    /// <summary>開いているカテゴリを閉じて、カテゴリの一覧に戻る（「&lt; Rendering」）。</summary>
    public void CloseCategory()
    {
        OpenCategory = null;
    }

    /// <summary>引数は <see cref="AddComponentItemViewModel"/>。追加済みは実行できない。Undo の履歴に 1 件積む。</summary>
    public IRelayCommand<AddComponentItemViewModel> AddCommand { get; }

    public void Dispose()
    {
        _scene.Changed -= OnSceneChanged;
        if (_running is not null)
        {
            _running.Changed -= OnSceneChanged;
        }
    }

    private HashSet<string> OwnedTypes()
    {
        HashSet<string> owned = _scene.Find(_entity)?.Components.Select(component => component.TypeName).ToHashSet() ?? [];
        owned.UnionWith(_running?.Find(_entity)?.Components.Select(component => component.TypeName) ?? []);
        return owned;
    }

    private void Add(AddComponentItemViewModel? item)
    {
        if (item is { IsEnabled: true })
        {
            _undo.Execute(new AddComponentCommand(_scene, _entity, _schema, item.TypeName));
        }
    }

    // Undo、Redo、ランタイムからの変更でも、追加済みの印を合わせる。
    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        if (!e.Changes.Any(change => change is ComponentAdded or ComponentRemoved or DocumentReplaced))
        {
            return;
        }
        var owned = OwnedTypes();
        foreach (var item in AllItems)
        {
            item.IsAdded = owned.Contains(item.TypeName);
        }
        AddCommand.NotifyCanExecuteChanged();
    }
}
