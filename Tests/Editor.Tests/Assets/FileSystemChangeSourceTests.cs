using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Assets;

// FR-PRJ-03: 実際の OS の監視。保存の仕方で届き方が違うので、直接書くものと、別名で書いて入れ替えるものを確かめる。
public sealed class FileSystemChangeSourceTests : IDisposable
{
    private readonly AssetProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    private sealed class Collector : IDisposable
    {
        private readonly List<FileChange> _received = [];
        private readonly Lock _gate = new();
        private readonly FileSystemChangeSource _source;

        public Collector(string folder)
        {
            _source = new FileSystemChangeSource(folder);
            _source.Changed += batch =>
            {
                lock (_gate)
                {
                    _received.AddRange(batch);
                }
            };
        }

        public async Task<List<FileChange>> WaitForAsync(Func<List<FileChange>, bool> done)
        {
            var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(5);
            while (DateTime.UtcNow < deadline)
            {
                lock (_gate)
                {
                    if (done(_received))
                    {
                        return [.. _received];
                    }
                }
                await Task.Delay(20);
            }
            lock (_gate)
            {
                return [.. _received];
            }
        }

        public void Dispose()
        {
            _source.Dispose();
        }
    }

    [Fact]
    public async Task AWrittenFile_IsReported()
    {
        var path = _project.Full("Assets/Sky.volumeprofile");
        _project.Write("Assets/Sky.volumeprofile", "first");
        using var collector = new Collector(_project.Full("Assets"));

        File.WriteAllText(path, "second");
        File.WriteAllText(path, "third");

        var changes = await collector.WaitForAsync(list => list.Any(change => change.FullPath == path));
        Assert.Contains(changes, change => change.FullPath == path && change.Kind == FileChangeKind.Changed);
    }

    [Fact]
    public async Task ARenamedFile_IsReportedAsDeletedAndCreated()
    {
        _project.Write("Assets/Before.png");
        using var collector = new Collector(_project.Full("Assets"));

        File.Move(_project.Full("Assets/Before.png"), _project.Full("Assets/After.png"));

        var changes = await collector.WaitForAsync(list => list.Count >= 2);
        Assert.Contains(new FileChange(_project.Full("Assets/Before.png"), FileChangeKind.Deleted), changes);
        Assert.Contains(new FileChange(_project.Full("Assets/After.png"), FileChangeKind.Created), changes);
    }

    [Fact]
    public async Task AFileReplacedThroughATemporaryName_IsReported()
    {
        var path = _project.Full("Assets/Sky.volumeprofile");
        _project.Write("Assets/Sky.volumeprofile", "first");
        using var collector = new Collector(_project.Full("Assets"));

        File.WriteAllText(path + ".tmp", "second");
        File.Move(path + ".tmp", path, overwrite: true);

        var changes = await collector.WaitForAsync(list => list.Any(change => change.FullPath == path));
        Assert.Contains(changes, change => change.FullPath == path);
    }
}
