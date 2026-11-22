using System.IO;

namespace SDEngine.Editor.UiTests;

/// <summary>テストごとの使い捨てのフォルダ。</summary>
internal sealed class TempFolder : IDisposable
{
    private TempFolder(string path) => Path = path;

    public string Path { get; }

    public static TempFolder Create()
    {
        var path = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "SDEngine.UiTests", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(path);
        return new TempFolder(path);
    }

    public void Dispose() => Directory.Delete(Path, recursive: true);
}
