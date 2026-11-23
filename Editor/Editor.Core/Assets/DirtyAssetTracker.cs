using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 未保存のアセット（Volume Profile など）の一覧（13_Volume §3.2、25_Inspector 3.4 節）。
/// 保存のコマンド（<see cref="SaveAllCommand"/>）は、未保存のものだけをすべて書く（シーンは書かない）。File メニューの Save は、
/// シーンと一緒に <see cref="SaveAll"/> を呼ぶ <c>SaveService</c>（FR-EDT-09）につなぐ。終了時の保存確認も、この一覧を使う
/// （<c>UnsavedChangesGuard</c>）。Ctrl+S のキーは File メニューの項目のキーとして、MainWindow がつなぐ（Unity 互換のショートカットは FR-EDT-07）。
/// </summary>
public sealed class DirtyAssetTracker
{
    private readonly List<ISavableAsset> _assets = [];
    private readonly RelayCommand _saveAll;

    public DirtyAssetTracker()
    {
        _saveAll = new RelayCommand(SaveAllFromCommand, () => HasDirty);
    }

    /// <summary>未保存のアセット。登録した順。</summary>
    public IReadOnlyList<ISavableAsset> DirtyAssets => [.. _assets.Where(asset => asset.IsDirty)];

    public bool HasDirty => _assets.Any(asset => asset.IsDirty);

    /// <summary>未保存のものをすべて書く。未保存が無いあいだは実行できない。</summary>
    public ICommand SaveAllCommand => _saveAll;

    /// <summary>
    /// <see cref="SaveAllCommand"/> で保存できないものがあったとき。画面とログが受ける（FR-EDT-09）。受け手が無いときは、
    /// 失敗を握りつぶさないよう、コマンドが例外をそのまま出す。
    /// </summary>
    public event EventHandler<AggregateException>? SaveFailed;

    /// <summary>未保存のアセットの集まりが変わったとき（登録、登録の解除、編集、保存）。</summary>
    public event EventHandler? Changed;

    /// <summary>追跡を始める。同じものを 2 回登録しても 1 つだけ追跡する。</summary>
    public void Register(ISavableAsset asset)
    {
        if (_assets.Contains(asset))
        {
            return;
        }
        _assets.Add(asset);
        asset.DirtyChanged += OnDirtyChanged;
        if (asset.IsDirty)
        {
            RaiseChanged();
        }
    }

    public void Unregister(ISavableAsset asset)
    {
        if (!_assets.Remove(asset))
        {
            return;
        }
        asset.DirtyChanged -= OnDirtyChanged;
        if (asset.IsDirty)
        {
            RaiseChanged();
        }
    }

    /// <summary>
    /// 未保存のものを、登録した順にすべて書く。1 つが失敗しても残りは書き、失敗は最後にまとめて <see cref="AggregateException"/> で出す
    /// （失敗したものは未保存のまま）。
    /// </summary>
    public void SaveAll()
    {
        var failures = new List<Exception>();
        foreach (var asset in DirtyAssets)
        {
            try
            {
                asset.Save();
            }
            catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or InvalidOperationException
                                               or VolumeProfileException or MaterialException)
            {
                failures.Add(new IOException($"{asset.Name} を保存できない: {exception.Message}", exception));
            }
        }
        if (failures.Count > 0)
        {
            throw new AggregateException("保存できないアセットがある", failures);
        }
    }

    private void SaveAllFromCommand()
    {
        try
        {
            SaveAll();
        }
        catch (AggregateException exception) when (SaveFailed is not null)
        {
            SaveFailed.Invoke(this, exception);
        }
    }

    private void OnDirtyChanged(object? sender, EventArgs e)
    {
        RaiseChanged();
    }

    private void RaiseChanged()
    {
        _saveAll.NotifyCanExecuteChanged();
        Changed?.Invoke(this, EventArgs.Empty);
    }
}
