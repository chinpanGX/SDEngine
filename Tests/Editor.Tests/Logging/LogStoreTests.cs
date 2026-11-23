using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Logging;

// 受け入れ条件 1: ログの転送（FR-EDT-12）
public sealed class LogStoreTests
{
    [Fact]
    public void LogBatchEntriesAreAddedInOrderAndLatestIsTheLast()
    {
        var store = new LogStore();
        new LogBatchHandler(store).Handle(TestMessages.LogBatch(("Info", "a"), ("Warning", "b")));

        Assert.Equal(["a", "b"], store.Entries.Select(entry => entry.Message));
        Assert.Equal("b", store.Latest!.Message);
        Assert.Equal(LogLevel.Warning, store.Latest.Level);
    }

    [Fact]
    public void ShaderErrorKeepsCategoryAndAsset()
    {
        var store = new LogStore();
        var batch = new LogBatch
        {
            Entries =
            [
                new LogEntryMessage
                {
                    Level = "Error",
                    Time = 1763900000000,
                    Category = "Shader",
                    Message = "コンパイルに失敗した",
                    File = "Shaders/Lit.hlsl",
                    Line = 12,
                    Asset = "Shaders/Lit.hlsl",
                },
            ],
        };

        new LogBatchHandler(store).Handle(batch);

        var entry = Assert.Single(store.Entries);
        Assert.Equal("Shader", entry.Category);
        Assert.Equal("Shaders/Lit.hlsl", entry.Asset);
        Assert.Equal(LogLevel.Error, entry.Level);
        Assert.Equal(12, entry.Line);
        Assert.Equal(DateTimeOffset.FromUnixTimeMilliseconds(1763900000000), entry.Time);
    }

    [Fact]
    public void EditorEntriesGoToTheSameStoreWithTheEditorCategory()
    {
        var store = new LogStore(new TestTimeProvider());
        var added = new List<LogEntry>();
        store.EntryAdded += added.Add;

        new LogBatchHandler(store).Handle(TestMessages.LogBatch(("Info", "from runtime")));
        store.AddEditorEntry(LogLevel.Warning, "レイアウトを読めない");

        Assert.Equal(["from runtime", "レイアウトを読めない"], store.Entries.Select(entry => entry.Message));
        Assert.Equal(store.Entries, added);
        Assert.Equal(LogEntry.EditorCategory, store.Latest!.Category);
        Assert.Equal(LogLevel.Warning, store.Latest.Level);
    }

    [Fact]
    public void UnknownLevelIsShownAsInfoAndABadTimeDoesNotThrow()
    {
        var store = new LogStore();
        var batch = new LogBatch
        {
            Entries = [new LogEntryMessage { Level = "Verbose", Time = long.MaxValue, Message = "x" }],
        };

        new LogBatchHandler(store).Handle(batch);

        Assert.Equal(LogLevel.Info, store.Latest!.Level);
        Assert.Equal(DateTimeOffset.UnixEpoch, store.Latest.Time);
    }

    [Fact]
    public void LogBatchSample_IsAddedThroughTheRouter()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var router = new RuntimeEventRouter(channel);
        var store = new LogStore();
        new LogBatchHandler(store).Attach(router);

        channel.RaiseMessage(Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", "LogBatch.json"))));

        Assert.Equal(2, store.Entries.Count);
        Assert.Equal("Shader", store.Entries[0].Category);
        Assert.Equal("起動した", store.Latest!.Message);
    }
}
