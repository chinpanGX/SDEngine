namespace SDEngine.Editor.Core.Platform;

/// <summary>OS のごみ箱の窓口。</summary>
public interface IRecycleBin
{
    /// <summary>絶対パスのファイルとフォルダを、渡した順に送る。</summary>
    /// <exception cref="IOException">1 つでも送れないとき。先のものは、送り終えていることがある。</exception>
    void Send(IReadOnlyList<string> fullPaths);
}
