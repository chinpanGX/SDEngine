using System.Diagnostics;
using System.IO;
using SDEngine.Editor.Core.Hub;

namespace SDEngine.Hub;

/// <summary>Hub.exe と同じフォルダの Editor.exe を起動する。</summary>
internal sealed class EditorLauncher : IEditorLauncher
{
    public void Launch(IReadOnlyList<string> arguments)
    {
        var startInfo = new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory, "Editor.exe"))
        {
            UseShellExecute = false,
            WorkingDirectory = AppContext.BaseDirectory,
        };
        foreach (var argument in arguments)
        {
            startInfo.ArgumentList.Add(argument);
        }
        using var process = Process.Start(startInfo);
    }
}
