using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector のヘッダの下に出す Prefab の行（インスタンスを 1 つ選んでいるとき）。Open、Select、Overrides のボタンを持つ。
/// Open は Prefab Mode ができるまで、Overrides は上書きの一覧ができるまで、押せない（ボタンは出す）。
/// </summary>
public sealed class PrefabHeaderViewModel
{
    private readonly string _sourcePrefab;
    private readonly Func<string, string?>? _pathOfGuid;
    private readonly AssetSelectionService? _assetSelection;

    /// <param name="sourcePrefab">元の Prefab の GUID（32 桁）。</param>
    /// <param name="pathOfGuid">GUID からプロジェクトのパスを引く。null のときと、引けないときは、Select は何もしない。</param>
    /// <param name="assetSelection">Project の選択。null のときは、Select を押せない。</param>
    public PrefabHeaderViewModel(string sourcePrefab, Func<string, string?>? pathOfGuid, AssetSelectionService? assetSelection)
    {
        _sourcePrefab = sourcePrefab;
        _pathOfGuid = pathOfGuid;
        _assetSelection = assetSelection;
        OpenCommand = new RelayCommand(() => { }, () => false);
        SelectCommand = new RelayCommand(Select, () => _pathOfGuid is not null && _assetSelection is not null);
        OverridesCommand = new RelayCommand(() => { }, () => false);
    }

    /// <summary>元の Prefab を Prefab Mode で開く。Prefab Mode ができるまで押せない。</summary>
    public IRelayCommand OpenCommand { get; }

    /// <summary>Project で元の Prefab を選ぶ。</summary>
    public IRelayCommand SelectCommand { get; }

    /// <summary>上書きの一覧を出す。一覧ができるまで押せない。</summary>
    public IRelayCommand OverridesCommand { get; }

    private void Select()
    {
        if (_pathOfGuid?.Invoke(_sourcePrefab) is { } path)
        {
            _assetSelection?.Select(path);
        }
    }
}
