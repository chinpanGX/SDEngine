using SDEngine.Editor.Core.Connection;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>デバッガがつながっているかを、決めた値で答える偽物。</summary>
public sealed class FakeDebuggerProbe(bool attached) : IDebuggerProbe
{
    public bool Attached { get; set; } = attached;

    public bool IsDebuggerAttached(int processId) => Attached;
}
