using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>選択リストの 1 行。None は <see cref="Value"/> が null。</summary>
/// <param name="Name">行の名前。</param>
/// <param name="Detail">名前の横に出す補足（アセットの場所、エンティティの親など）。無ければ空。</param>
/// <param name="Value">選んだとき割り当てるもの（アセットは <see cref="AssetDragData"/>、エンティティは <see cref="Data.EntityId"/>）。None は null。</param>
public sealed record PickerItem(string Name, string Detail, object? Value)
{
    public bool IsNone => Value is null;
}

/// <summary>
/// 選択リスト（Unity の Object Picker と同じ形。FR-INS-07）。検索欄、None、欄に合うものの一覧を出し、行をダブルクリックで
/// 割り当てて閉じる。アセット参照の欄とエンティティ参照の欄が使う。アセットの探し方は Project の検索の仕組み
/// （<see cref="AssetReferenceCatalog"/>。FR-PRJ-07）で、サブアセットは親のアセットと別の行で並ぶ。
/// 割り当ては <c>assign</c> が行う（欄の確定。Undo 1 回）。
/// </summary>
public sealed partial class AssetPickerViewModel : ObservableObject
{
    public const string NoneName = "None";

    private readonly Func<string, IReadOnlyList<PickerItem>> _find;
    private readonly Action<object?> _assign;
    private IReadOnlyList<PickerItem> _items;

    /// <param name="title">窓の題。</param>
    /// <param name="find">検索の文字から、None を除いた行の一覧を作る（空の文字は全部）。</param>
    /// <param name="assign">選んだ行の <see cref="PickerItem.Value"/>（None は null）を割り当てる。</param>
    public AssetPickerViewModel(string title, Func<string, IReadOnlyList<PickerItem>> find, Action<object?> assign)
    {
        Title = title;
        _find = find;
        _assign = assign;
        _items = Build(string.Empty);
        ChooseCommand = new RelayCommand<PickerItem?>(Choose);
    }

    /// <summary>アセット用。欄の種類（<c>assetType</c>）に合うアセットを <paramref name="catalog"/> から探す。catalog が無いときは、None だけが並ぶ。</summary>
    public static AssetPickerViewModel ForAssets(string assetType, AssetReferenceCatalog? catalog, Action<AssetDragData?> assign)
    {
        return new AssetPickerViewModel(
            $"Select {assetType}",
            text => catalog is null
                ? []
                : [.. catalog.Find(assetType, text).Select(candidate => new PickerItem(candidate.Name, candidate.Path, candidate.Data))],
            value => assign(value as AssetDragData));
    }

    public string Title { get; }

    private string _searchText = string.Empty;

    /// <summary>検索欄。変えると <see cref="Items"/> が絞られる。</summary>
    public string SearchText
    {
        get => _searchText;
        set
        {
            if (SetProperty(ref _searchText, value ?? string.Empty))
            {
                Items = Build(_searchText);
            }
        }
    }

    /// <summary>先頭が None、続いて合う行。</summary>
    public IReadOnlyList<PickerItem> Items
    {
        get => _items;
        private set => SetProperty(ref _items, value);
    }

    /// <summary>今選んでいる（クリックした）行。</summary>
    [ObservableProperty]
    private PickerItem? _selected;

    /// <summary>割り当てを終えて、窓を閉じてよいとき（行のダブルクリックのあと）。</summary>
    public event EventHandler? CloseRequested;

    /// <summary>行のダブルクリック。割り当てて、閉じる。引数が null のときは何もしない。</summary>
    public IRelayCommand<PickerItem?> ChooseCommand { get; }

    /// <summary>行を割り当てて、閉じる（None の行は、割り当てを外す）。</summary>
    public void Choose(PickerItem? item)
    {
        if (item is null)
        {
            return;
        }
        _assign(item.Value);
        CloseRequested?.Invoke(this, EventArgs.Empty);
    }

    private IReadOnlyList<PickerItem> Build(string text)
    {
        return [new PickerItem(NoneName, string.Empty, null), .. _find(text)];
    }
}
