using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector のヘッダの下に出す Prefab の行（インスタンスを 1 つ選んでいるとき）。Open、Select、Overrides のボタンを持つ。
/// Open は、元の Prefab を Prefab Mode で開く（開く先が無いときは押せない。ボタンは出す）。Overrides は、上書きの一覧（<see cref="Overrides"/>）を開く。
/// </summary>
public sealed class PrefabHeaderViewModel : ObservableObject
{
    private readonly string _sourcePrefab;
    private readonly Func<string, string?>? _pathOfGuid;
    private readonly AssetSelectionService? _assetSelection;
    private readonly Func<OverridesListViewModel>? _createOverrides;
    private OverridesListViewModel? _overrides;
    private bool _isOverridesOpen;

    /// <param name="sourcePrefab">元の Prefab の GUID（32 桁）。</param>
    /// <param name="pathOfGuid">GUID からプロジェクトのパスを引く。null のときと、引けないときは、Select は何もしない。</param>
    /// <param name="assetSelection">Project の選択。null のときは、Select を押せない。</param>
    /// <param name="createOverrides">上書きの一覧を作る。null のときは、Overrides を押せない。</param>
    /// <param name="open">元の Prefab を Prefab Mode で開く。null のときは、Open を押せない。</param>
    public PrefabHeaderViewModel(
        string sourcePrefab, Func<string, string?>? pathOfGuid, AssetSelectionService? assetSelection,
        Func<OverridesListViewModel>? createOverrides = null, Action? open = null)
    {
        _sourcePrefab = sourcePrefab;
        _pathOfGuid = pathOfGuid;
        _assetSelection = assetSelection;
        _createOverrides = createOverrides;
        OpenCommand = new RelayCommand(() => open?.Invoke(), () => open is not null);
        SelectCommand = new RelayCommand(Select, () => _pathOfGuid is not null && _assetSelection is not null);
        OverridesCommand = new RelayCommand(OpenOverrides, () => _createOverrides is not null);
    }

    /// <summary>元の Prefab を Prefab Mode で開く。開く先が無いときは押せない。</summary>
    public IRelayCommand OpenCommand { get; }

    /// <summary>Project で元の Prefab を選ぶ。</summary>
    public IRelayCommand SelectCommand { get; }

    /// <summary>上書きの一覧を開く。開いているときは閉じる。</summary>
    public IRelayCommand OverridesCommand { get; }

    /// <summary>上書きの一覧。開くまで null。</summary>
    public OverridesListViewModel? Overrides
    {
        get => _overrides;
        private set => SetProperty(ref _overrides, value);
    }

    /// <summary>上書きの一覧を開いているか。一覧の外を押すと、画面の側が false にする。</summary>
    public bool IsOverridesOpen
    {
        get => _isOverridesOpen;
        set => SetProperty(ref _isOverridesOpen, value);
    }

    /// <summary>開いている一覧を、今の上書きで作り直す（Apply、Revert、Undo のあと）。</summary>
    public void Refresh()
    {
        if (IsOverridesOpen)
        {
            Overrides?.Refresh();
        }
    }

    private void OpenOverrides()
    {
        if (_createOverrides is null)
        {
            return;
        }
        if (IsOverridesOpen)
        {
            // 開いているときに押したら閉じる。
            IsOverridesOpen = false;
            return;
        }

        Overrides = _createOverrides();
        IsOverridesOpen = true;
    }

    private void Select()
    {
        if (_pathOfGuid?.Invoke(_sourcePrefab) is { } path)
        {
            _assetSelection?.Select(path);
        }
    }
}
