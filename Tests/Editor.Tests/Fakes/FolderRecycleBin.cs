using System.IO;
using SDEngine.Editor.Core.Platform;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>ごみ箱の偽物。本物のごみ箱の代わりに、一時フォルダへ移す。<see cref="Dispose"/> で、移したものを消す。</summary>
public sealed class FolderRecycleBin : IRecycleBin, IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "sdengine-bin-" + Guid.NewGuid().ToString("N"));
    private readonly List<IReadOnlyList<string>> _sent = [];
    private int _moved;

    /// <summary>1 回の <see cref="Send"/> で渡されたパスの並び。</summary>
    public IReadOnlyList<IReadOnlyList<string>> Sent => _sent;

    /// <summary>この数だけ移してから <see cref="IOException"/> を投げる。null なら失敗しない。</summary>
    public int? FailAfter { get; set; }

    public void Send(IReadOnlyList<string> fullPaths)
    {
        _sent.Add([.. fullPaths]);
        Directory.CreateDirectory(_folder);
        for (var index = 0; index < fullPaths.Count; ++index)
        {
            if (index == FailAfter)
            {
                throw new IOException("偽のごみ箱の失敗");
            }
            var destination = Path.Combine(_folder, $"{_moved++}");
            if (Directory.Exists(fullPaths[index]))
            {
                Directory.Move(fullPaths[index], destination);
            }
            else
            {
                File.Move(fullPaths[index], destination);
            }
        }
    }

    public void Dispose()
    {
        if (Directory.Exists(_folder))
        {
            Directory.Delete(_folder, recursive: true);
        }
    }
}
