using Wire = SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Tests.Logging;

internal static class TestMessages
{
    /// <summary>(level, message) の並びから <c>LogBatch</c> を作る。</summary>
    public static Wire.LogBatch LogBatch(params (string Level, string Message)[] entries)
    {
        return new Wire.LogBatch
        {
            Entries = entries
                .Select((entry, index) => new Wire.LogEntryMessage
                {
                    Level = entry.Level,
                    Time = 1763900000000 + index,
                    Category = "General",
                    Message = entry.Message,
                })
                .ToList(),
        };
    }
}
