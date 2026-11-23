using SDEngine.Editor.Core.Logging;

namespace SDEngine.Editor.Tests.Console;

internal static class LogFixture
{
    private static readonly DateTimeOffset s_time = new(2026, 11, 23, 12, 1, 3, TimeSpan.Zero);

    public static LogEntry Entry(LogLevel level, string text)
    {
        return new LogEntry(level, s_time, "General", text);
    }
}
