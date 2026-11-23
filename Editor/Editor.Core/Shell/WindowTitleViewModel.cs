using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// メインウィンドウのタイトル（FR-EDT-09）。「シーンの名前 - SDEngine Editor」で、未保存のシーン、または未保存のアセット
/// （Profile、Material）があるときは、名前のあとに <c>*</c> を付ける。
/// </summary>
public sealed partial class WindowTitleViewModel : ObservableObject
{
    public const string ProductName = "SDEngine Editor";

    private readonly SceneDocument _scene;
    private readonly DirtyAssetTracker _assets;

    [ObservableProperty]
    private string _title;

    public WindowTitleViewModel(SceneDocument scene, DirtyAssetTracker assets)
    {
        _scene = scene;
        _assets = assets;
        _title = Compute();
        scene.MetadataChanged += (_, _) => Refresh();
        scene.Changed += (_, _) => Refresh();
        assets.Changed += (_, _) => Refresh();
    }

    private void Refresh()
    {
        Title = Compute();
    }

    private string Compute()
    {
        var mark = _scene.IsDirty || _assets.HasDirty ? "*" : string.Empty;
        return $"{_scene.DisplayName}{mark} - {ProductName}";
    }
}
