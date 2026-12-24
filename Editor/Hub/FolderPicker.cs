using Microsoft.Win32;
using SDEngine.Editor.Core.Hub;

namespace SDEngine.Hub;

/// <summary>Windows のフォルダを選ぶ画面。</summary>
internal sealed class FolderPicker : IFolderPicker
{
    public string? Pick()
    {
        var dialog = new OpenFolderDialog();
        return dialog.ShowDialog() == true ? dialog.FolderName : null;
    }
}
