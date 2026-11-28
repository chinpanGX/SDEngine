using System.Windows;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Inspector;

/// <summary>Scene と Volume Profile のアセットの Inspector の行（AssetInspectors.xaml）のイベントの処理。</summary>
public partial class AssetInspectors : ResourceDictionary
{
    public AssetInspectors()
    {
        InitializeComponent();
    }

    private void OnAssetSaveClick(object sender, RoutedEventArgs e)
    {
        if (sender is FrameworkElement { DataContext: VolumeProfileAssetInspectorViewModel profile })
        {
            profile.Save();
        }
    }
}
