using System.Windows.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Volume の Inspector の Profile の行（「Profile ｜ 名前 ｜ [New] [Clone]」）。Volume の <c>profile</c> のパスと、そのファイルを読んだ
/// Profile の名前（未保存のときは名前のあとに *）を出す。既にある Profile は、ドロップ（<see cref="Drop"/>）と選択リスト
/// （<see cref="CreatePicker"/>）で欄に割り当てる（<c>profile</c> は GUID の文字列で保存する）。
/// </summary>
public sealed class VolumeProfileRowViewModel : InspectorRowViewModel, IDisposable
{
    private readonly Action<AssetDragData?>? _assign;
    private readonly AssetReferenceCatalog? _catalog;
    private string _path = string.Empty;
    private VolumeProfileDocument? _profile;
    private string? _error;
    private bool _isMissing;

    /// <param name="assign">Profile の割り当て（Undo 1 回）。無いとき、割り当ては受け付けない。</param>
    /// <param name="catalog">選択リストが Profile を探す窓口。無いとき、選択リストは None だけになる。</param>
    internal VolumeProfileRowViewModel(
        ICommand newCommand, ICommand cloneCommand, Action<AssetDragData?>? assign = null, AssetReferenceCatalog? catalog = null)
    {
        NewCommand = newCommand;
        CloneCommand = cloneCommand;
        _assign = assign;
        _catalog = catalog;
    }

    /// <summary>欄が受ける種類（Volume Profile）。</summary>
    public string AssetType => AssetTypeResolver.VolumeProfile;

    /// <summary>ドロップで受けられるか（Volume Profile で、サブアセットでないアセット）。</summary>
    public bool CanAccept(AssetDragData? data)
    {
        return _assign is not null && data is { IsSubAsset: false } && data.Accepts(AssetType);
    }

    /// <summary>ドロップ。受けられれば割り当てて true、受けられなければ何もせず false。</summary>
    public bool Drop(AssetDragData? data)
    {
        if (!CanAccept(data))
        {
            return false;
        }
        _assign!(data);
        return true;
    }

    /// <summary>割り当てる（None は null）。Undo 1 回。</summary>
    public void Assign(AssetDragData? data)
    {
        _assign?.Invoke(data);
    }

    /// <summary>選択リスト。割り当ては <see cref="Assign"/>。</summary>
    public AssetPickerViewModel CreatePicker()
    {
        return AssetPickerViewModel.ForAssets(AssetType, _catalog, Assign);
    }

    public override string Label => "Profile";

    public override bool IsVisible => true;

    /// <summary>UI 自動化の ID（名前の欄。ボタンはこれに <c>.New</c>、<c>.Clone</c>）。</summary>
    public string AutomationId => $"Inspector.{VolumeEditorViewModel.TypeName}.{VolumeEditorViewModel.ProfileField}";

    /// <summary>Volume の <c>profile</c>（プロジェクトの根からの相対のパス。割り当てが無いときは空）。</summary>
    public string Path
    {
        get => _path;
        private set
        {
            if (SetProperty(ref _path, value))
            {
                OnPropertyChanged(nameof(DisplayText));
                OnPropertyChanged(nameof(ToolTip));
            }
        }
    }

    /// <summary>パスの Profile。割り当てが無い、ファイルが無い、読めないときは null。</summary>
    public VolumeProfileDocument? Profile => _profile;

    public bool HasProfile => _profile is not null;

    /// <summary>パスがあるのに Profile を読めなかった理由（ファイルが無い、形が違う）。問題が無ければ null。</summary>
    public string? Error
    {
        get => _error;
        private set
        {
            if (SetProperty(ref _error, value))
            {
                OnPropertyChanged(nameof(ToolTip));
            }
        }
    }

    /// <summary>欄の文字。Profile があれば名前（未保存のとき *）、割り当てた Profile が消えていれば「Missing (Volume Profile)」、ほかの理由で無ければパス、割り当てが無ければ「None (Volume Profile)」。</summary>
    public string DisplayText
    {
        get
        {
            if (_profile is not null)
            {
                return _profile.DisplayName;
            }
            if (_isMissing)
            {
                return "Missing (Volume Profile)";
            }
            return _path.Length > 0 ? _path : "None (Volume Profile)";
        }
    }

    /// <summary>欄に重ねて出す説明（パスと、読めなかったときの理由）。</summary>
    public string ToolTip => _error is null ? _path : $"{_path}\n{_error}";

    /// <summary>[New]。<c>Assets/Scenes/&lt;シーン名&gt;/</c>（シーンが未保存のときは <c>Assets/</c>）に空の Profile を作って割り当てる（Undo 1 回）。</summary>
    public ICommand NewCommand { get; }

    /// <summary>[Clone]。元の Profile と同じフォルダに複製を作って割り当てる（Undo 1 回）。Profile が無いときは実行できない。</summary>
    public ICommand CloneCommand { get; }

    /// <param name="wasDeleted">パスのファイルを、このセッションで削除したか。</param>
    internal void Update(string path, VolumeProfileDocument? profile, string? error, bool wasDeleted)
    {
        var isMissing = profile is null && (wasDeleted || AssetGuid.TryParse(path.Trim(), out _));
        if (_isMissing != isMissing)
        {
            _isMissing = isMissing;
            OnPropertyChanged(nameof(DisplayText));
        }
        if (!ReferenceEquals(_profile, profile))
        {
            if (_profile is not null)
            {
                _profile.DirtyChanged -= OnDirtyChanged;
            }
            _profile = profile;
            if (_profile is not null)
            {
                _profile.DirtyChanged += OnDirtyChanged;
            }
            OnPropertyChanged(nameof(Profile));
            OnPropertyChanged(nameof(HasProfile));
            OnPropertyChanged(nameof(DisplayText));
        }
        Path = path;
        Error = error;
        (CloneCommand as CommunityToolkit.Mvvm.Input.IRelayCommand)?.NotifyCanExecuteChanged();
    }

    public void Dispose()
    {
        if (_profile is not null)
        {
            _profile.DirtyChanged -= OnDirtyChanged;
            _profile = null;
        }
    }

    private void OnDirtyChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(DisplayText));
    }
}
