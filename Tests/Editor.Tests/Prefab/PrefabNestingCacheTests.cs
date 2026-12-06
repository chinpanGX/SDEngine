using SDEngine.Editor.Core.Prefab;
using Xunit;

namespace SDEngine.Editor.Tests.PrefabFiles;

/// <summary>入れ子の循環の検査が、更新時刻の変わらないファイルを読み直さない。</summary>
public sealed class PrefabNestingCacheTests : IDisposable
{
    private const string Outer = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    private const string Middle = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    private const string Inner = "cccccccccccccccccccccccccccccccc";

    private readonly DirectoryInfo _dir = Directory.CreateTempSubdirectory("sd-nesting");
    private int _reads;

    public void Dispose()
    {
        _dir.Delete(true);
    }

    [Fact]
    public void SecondCheck_ReadsNoFile()
    {
        Write(Outer, Middle, new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc));
        Write(Middle, Inner, new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc));
        Write(Inner, null, new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc));
        var cache = NewCache();

        Assert.True(PrefabDependencyGraph.WouldCreateCycle(Inner, Outer, cache.NestedOf));
        Assert.Equal(2, _reads);

        _reads = 0;
        Assert.True(PrefabDependencyGraph.WouldCreateCycle(Inner, Outer, cache.NestedOf));
        Assert.Equal(0, _reads);
    }

    [Fact]
    public void ChangedInnerFile_IsReadAgainAlone_AndTheNewCycleIsRefused()
    {
        var old = new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc);
        Write(Outer, Middle, old);
        Write(Middle, Inner, old);
        Write(Inner, null, old);
        var cache = NewCache();
        Assert.False(PrefabDependencyGraph.WouldCreateCycle(Outer, Middle, cache.NestedOf));
        _reads = 0;

        // 一番中の Prefab に外の Prefab の入れ子を足すと、外の中に Middle を置くのは輪になる。
        Write(Inner, Outer, old.AddHours(1));
        Assert.True(PrefabDependencyGraph.WouldCreateCycle(Outer, Middle, cache.NestedOf));
        Assert.Equal(1, _reads);
    }

    [Fact]
    public void DeletedFile_HasNoNestedPrefabs()
    {
        Write(Outer, Middle, new DateTime(2026, 1, 1, 0, 0, 0, DateTimeKind.Utc));
        var cache = NewCache();
        Assert.Equal([Middle], cache.NestedOf(Outer));

        File.Delete(PathOf(Outer));
        Assert.Empty(cache.NestedOf(Outer));
    }

    private PrefabNestingCache NewCache()
    {
        return new PrefabNestingCache(PathOf, path =>
        {
            _reads++;
            return File.ReadAllText(path);
        });
    }

    private string PathOf(string guid)
    {
        return Path.Combine(_dir.FullName, guid + ".prefab");
    }

    private void Write(string guid, string? nested, DateTime time)
    {
        var text = nested is null
            ? "--- !u!1 &1\nGameObject:\n  m_Name: Leaf\n"
            : "--- !u!1001 &1\nPrefabInstance:\n  m_SourcePrefab: {fileID: 100100000, guid: " + nested + ", type: 3}\n";
        File.WriteAllText(PathOf(guid), text);
        File.SetLastWriteTimeUtc(PathOf(guid), time);
    }
}
