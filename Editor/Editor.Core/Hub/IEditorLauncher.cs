namespace SDEngine.Editor.Core.Hub;

/// <summary>Editor.exe の起動。</summary>
public interface IEditorLauncher
{
    /// <summary>Editor.exe を <paramref name="arguments"/> で起動する。終わるのを待たない。</summary>
    /// <exception cref="System.ComponentModel.Win32Exception">起動できない。ファイルが無いときも同じ。</exception>
    void Launch(IReadOnlyList<string> arguments);
}
