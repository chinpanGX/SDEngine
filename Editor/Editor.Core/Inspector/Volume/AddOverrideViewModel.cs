using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Add Override のポップアップの中身（FR-INS-06、S-02）。一覧は型情報の <see cref="SchemaDocument.VolumeOverrides"/>
/// （<c>schema.json</c> の <c>volumeOverrides</c>）だけから作り、<c>components</c> は見ない（D-VOL-14）。
/// カテゴリは Post-processing、Lighting、Sky、Exposure の順（D-VOL-10。ほかのカテゴリは名前の順で後ろ）。カテゴリの中は表示名の順。
/// 検索文字が空のときはカテゴリの一覧（<see cref="Categories"/>）、開いたカテゴリの中が <see cref="VisibleItems"/>。検索文字があるときは、
/// 表示名に含む項目を、カテゴリをまたいだ 1 つの一覧（<see cref="VisibleItems"/>）にする。追加済みのオーバーライドは無効（灰色）。
/// ポップアップを開くたびに作り直す（検索文字は空から始まる）。
/// </summary>
public sealed class AddOverrideViewModel : ObservableObject, IDisposable
{
    // D-VOL-10 の並び。
    private static readonly string[] CategoryOrder = ["Post-processing", "Lighting", "Sky", "Exposure"];

    private readonly VolumeProfileDocument _profile;
    private readonly UndoStack _undo;
    private string _searchText = string.Empty;
    private string? _openCategory;

    public AddOverrideViewModel(VolumeProfileDocument profile, UndoStack undo, SchemaDocument schema)
    {
        _profile = profile;
        _undo = undo;

        var added = AddedTypes();
        AllItems =
        [
            .. schema.VolumeOverrides
                .Select(type => new AddComponentItemViewModel(type.TypeName, type.Category, added.Contains(type.TypeName)))
                .OrderBy(item => item.DisplayName, StringComparer.OrdinalIgnoreCase),
        ];
        Categories =
        [
            .. AllItems
                .GroupBy(item => item.Category)
                .OrderBy(group => CategoryRank(group.Key))
                .ThenBy(group => group.Key, StringComparer.OrdinalIgnoreCase)
                .Select(group => new AddComponentCategoryViewModel(group.Key, [.. group])),
        ];
        AddCommand = new RelayCommand<AddComponentItemViewModel>(Add, item => item is { IsEnabled: true });
        _profile.Changed += OnProfileChanged;
    }

    /// <summary>すべての項目（表示名の順）。</summary>
    public IReadOnlyList<AddComponentItemViewModel> AllItems { get; }

    /// <summary>D-VOL-10 の順。カテゴリの中は表示名の順。</summary>
    public IReadOnlyList<AddComponentCategoryViewModel> Categories { get; }

    public string SearchText
    {
        get => _searchText;
        set
        {
            if (SetProperty(ref _searchText, value ?? string.Empty))
            {
                NotifyView();
            }
        }
    }

    /// <summary>検索文字が空でない（一覧が、カテゴリをまたいだ 1 つの一覧になっている）。</summary>
    public bool IsSearching => _searchText.Length > 0;

    /// <summary>カテゴリの一覧を見せる（検索しておらず、カテゴリも開いていない）。</summary>
    public bool ShowsCategories => !IsSearching && _openCategory is null;

    /// <summary>項目の一覧（開いたカテゴリの中、または検索の結果）を見せる。</summary>
    public bool ShowsItems => !ShowsCategories;

    /// <summary>「&lt; Post-processing」の戻るボタンを見せる（カテゴリを開いていて、検索していない）。</summary>
    public bool ShowsBack => !IsSearching && _openCategory is not null;

    public string BackLabel => "< " + _openCategory;

    /// <summary>開いているカテゴリの名前。閉じているときは null。</summary>
    public string? OpenCategory
    {
        get => _openCategory;
        set
        {
            if (SetProperty(ref _openCategory, value))
            {
                NotifyView();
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

    /// <summary>引数は <see cref="AddComponentItemViewModel"/>。追加済みは実行できない。Undo の履歴に 1 件積む。</summary>
    public IRelayCommand<AddComponentItemViewModel> AddCommand { get; }

    /// <summary>開いているカテゴリを閉じて、カテゴリの一覧に戻る。</summary>
    public void CloseCategory()
    {
        OpenCategory = null;
    }

    public void Dispose()
    {
        _profile.Changed -= OnProfileChanged;
    }

    private static int CategoryRank(string category)
    {
        var index = Array.IndexOf(CategoryOrder, category);
        return index < 0 ? CategoryOrder.Length : index;
    }

    private HashSet<string> AddedTypes()
    {
        return [.. _profile.Components.Select(component => component.TypeName)];
    }

    private void Add(AddComponentItemViewModel? item)
    {
        if (item is { IsEnabled: true })
        {
            _undo.Execute(VolumeProfileCommands.AddComponent(_profile, item.TypeName));
        }
    }

    private void NotifyView()
    {
        OnPropertyChanged(nameof(IsSearching));
        OnPropertyChanged(nameof(ShowsCategories));
        OnPropertyChanged(nameof(ShowsItems));
        OnPropertyChanged(nameof(ShowsBack));
        OnPropertyChanged(nameof(BackLabel));
        OnPropertyChanged(nameof(VisibleItems));
    }

    // Undo、Redo でも、追加済みの印を合わせる。
    private void OnProfileChanged(object? sender, EventArgs e)
    {
        var added = AddedTypes();
        foreach (var item in AllItems)
        {
            item.IsAdded = added.Contains(item.TypeName);
        }
        AddCommand.NotifyCanExecuteChanged();
    }
}
