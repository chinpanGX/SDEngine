using System.Runtime.InteropServices;

namespace SDEngine.Editor.Core.Connection;

/// <summary>別のプロセスにデバッガがつながっているかを調べる。テストでは偽物に替える。</summary>
public interface IDebuggerProbe
{
    /// <summary><paramref name="processId"/> のプロセスにデバッガがつながっていれば true。調べられなければ false。</summary>
    bool IsDebuggerAttached(int processId);
}

/// <summary>
/// <c>CheckRemoteDebuggerPresent</c> で調べる（P/Invoke）。
/// ランタイムがブレークポイントで止まっているときに、「デバッガで停止中」と出すために使う。
/// </summary>
public sealed class DebuggerProbe : IDebuggerProbe
{
    private const uint QueryLimitedInformation = 0x1000;

    public bool IsDebuggerAttached(int processId)
    {
        var handle = OpenProcess(QueryLimitedInformation, false, (uint)processId);
        if (handle == IntPtr.Zero)
        {
            return false;
        }
        try
        {
            return CheckRemoteDebuggerPresent(handle, out var present) && present;
        }
        finally
        {
            CloseHandle(handle);
        }
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr OpenProcess(uint desiredAccess, [MarshalAs(UnmanagedType.Bool)] bool inheritHandle, uint processId);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CheckRemoteDebuggerPresent(IntPtr process, [MarshalAs(UnmanagedType.Bool)] out bool debuggerPresent);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CloseHandle(IntPtr handle);
}
