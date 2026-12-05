using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Project で選んだアセット（Material 以外）の Inspector の共通の部分。名前とパスを出す。
/// </summary>
public abstract class AssetInfoInspectorViewModel(string path) : ObservableObject, IDisposable
{
    /// <summary>プロジェクトの根からの「/」区切りのパス。</summary>
    public string Path { get; } = path;

    /// <summary>拡張子を除いた名前。</summary>
    public string Name => System.IO.Path.GetFileNameWithoutExtension(Path);

    /// <summary>種類の名前（見出しに出す）。</summary>
    public abstract string KindName { get; }

    public virtual void Dispose()
    {
    }
}

/// <summary>Scene のアセットの Inspector。名前とパスだけで、編集するプロパティを持たない。</summary>
public sealed class SceneAssetInspectorViewModel(string path) : AssetInfoInspectorViewModel(path)
{
    public override string KindName => "Scene";
}

/// <summary>Prefab のアセットの Inspector。「Open Prefab」のボタンを出す。</summary>
public sealed class PrefabAssetInspectorViewModel(string path, Action? open = null) : AssetInfoInspectorViewModel(path)
{
    public override string KindName => "Prefab";

    /// <summary>Prefab Mode で開く。開く先が無いときは押せない。</summary>
    public IRelayCommand OpenPrefabCommand { get; } = new RelayCommand(() => open?.Invoke(), () => open is not null);
}

/// <summary>
/// Volume Profile のアセットの Inspector。オーバーライドの一覧と Add Override（Volume の Inspector と同じ部品）を、
/// Profile 単体で出す。編集はメモリ上の Profile に入り（Undo 可能）、<see cref="Save"/> でファイルに書く。
/// </summary>
public sealed class VolumeProfileAssetInspectorViewModel : AssetInfoInspectorViewModel
{
    public VolumeProfileAssetInspectorViewModel(
        string path, VolumeProfileDocument profile, UndoStack undo, SchemaDocument schema, IExternalBrowser? browser, AssetReferenceCatalog? assets)
        : base(path)
    {
        Profile = profile;
        Overrides = new VolumeOverridesRowViewModel(undo, schema, browser, assets);
        Overrides.SetProfile(profile);
    }

    public override string KindName => "Volume Profile";

    public VolumeProfileDocument Profile { get; }

    /// <summary>オーバーライドの一覧と [Add Override]。</summary>
    public VolumeOverridesRowViewModel Overrides { get; }

    /// <summary>ファイルに書き、未保存の印を消す（保存の操作と同じ）。</summary>
    public void Save()
    {
        Profile.Save();
    }

    public override void Dispose()
    {
        Overrides.Dispose();
    }
}
