using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Project;

/// <summary>サブアセットの参照（D-CNV-09 の <c>{"guid", "fileID"}</c> の片方ずつ）。guid は親のアセットのパスから引く。</summary>
/// <param name="ParentPath">親のアセットのパス。</param>
/// <param name="FileId">親の <c>.meta</c> のサブアセットの表の <c>fileID</c>。</param>
public sealed record SubAssetReference(string ParentPath, long FileId);

/// <summary>アセット一覧の 1 行（FR-PRJ-01）。フォルダも 1 行になる。</summary>
public sealed partial class AssetItemViewModel : ObservableObject
{
    /// <summary>フォルダのアイコンの鍵。</summary>
    public const string FolderIconKey = "Folder";

    /// <summary>種類が決まらないファイルのアイコンの鍵。</summary>
    public const string GenericIconKey = "Generic";

    /// <param name="relativePath">リポジトリの直下からの「/」区切りの相対パス。</param>
    /// <param name="isFolder">フォルダか。</param>
    /// <param name="open">ダブルクリックの動作。フォルダは、そのフォルダへ移る。</param>
    public AssetItemViewModel(string relativePath, bool isFolder, Action<AssetItemViewModel> open)
    {
        RelativePath = relativePath;
        IsFolder = isFolder;
        var fileName = relativePath[(relativePath.LastIndexOf('/') + 1)..];
        Name = isFolder ? fileName : Path.GetFileNameWithoutExtension(fileName);
        AssetType = isFolder ? null : AssetTypeResolver.Resolve(relativePath);
        IconKey = isFolder ? FolderIconKey : AssetType ?? GenericIconKey;
        OpenCommand = new RelayCommand(() => open(this));
    }

    /// <summary>サブアセット（<c>.meta</c> の表の 1 項目。Mesh など）の行。名前は表の名前、<see cref="RelativePath"/> は親のアセットのパス。</summary>
    public AssetItemViewModel(SubAssetReference reference, string name, string assetType, Action<AssetItemViewModel> open)
    {
        ArgumentNullException.ThrowIfNull(reference);
        RelativePath = reference.ParentPath;
        SubAssetFileId = reference;
        Name = name;
        AssetType = assetType;
        IconKey = assetType;
        OpenCommand = new RelayCommand(() => open(this));
    }

    /// <summary>拡張子を除いた名前（フォルダはそのまま）。</summary>
    public string Name { get; }

    public string RelativePath { get; }

    /// <summary>種類の名前（<see cref="AssetTypeResolver"/>）。フォルダと、種類が決まらないファイルは null。</summary>
    public string? AssetType { get; }

    /// <summary>種類ごとのアイコンの鍵。Editor の <c>AssetIcons.xaml</c> が、字形に引く。必ず値がある。</summary>
    public string IconKey { get; }

    /// <summary>サブアセットの行のとき、親のアセットのパスと <c>fileID</c>。ふつうのアセットとフォルダは null（FR-PRJ-07）。</summary>
    public SubAssetReference? SubAssetFileId { get; }

    public bool IsFolder { get; }

    /// <summary>ダブルクリック。</summary>
    public IRelayCommand OpenCommand { get; }

    /// <summary>名前をその場で編集している最中か（F2、右クリック > Rename。FR-PRJ-05、D-EDT-18）。</summary>
    [ObservableProperty]
    private bool _isRenaming;

    /// <summary>編集中の名前。画面の入力欄に結び付ける。<see cref="ProjectViewModel.BeginRename"/> が、今の名前を入れる。</summary>
    [ObservableProperty]
    private string _editName = string.Empty;
}
