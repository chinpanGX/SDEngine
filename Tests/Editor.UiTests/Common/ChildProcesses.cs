using System.Runtime.InteropServices;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// 親のプロセス ID から、その子のプロセスを探す（Toolhelp）。UI テストが、<c>Editor.exe</c> が起動した <c>Runtime.exe</c> だけを
/// 強制終了するために使う（ほかのテストのランタイムを巻き込まない）。
/// </summary>
internal static class ChildProcesses
{
    private const uint SnapProcess = 0x00000002;

    /// <summary><paramref name="parentId"/> の子のうち、実行ファイルの名前が <paramref name="exeName"/> のプロセス ID。</summary>
    public static List<int> Find(int parentId, string exeName)
    {
        var found = new List<int>();
        var snapshot = CreateToolhelp32Snapshot(SnapProcess, 0);
        if (snapshot == new IntPtr(-1))
        {
            return found;
        }
        try
        {
            var entry = new ProcessEntry32 { Size = (uint)Marshal.SizeOf<ProcessEntry32>() };
            for (var ok = Process32First(snapshot, ref entry); ok; ok = Process32Next(snapshot, ref entry))
            {
                if (entry.ParentProcessId == parentId && string.Equals(entry.ExeFile, exeName, StringComparison.OrdinalIgnoreCase))
                {
                    found.Add((int)entry.ProcessId);
                }
            }
        }
        finally
        {
            CloseHandle(snapshot);
        }
        return found;
    }

    /// <summary><paramref name="parentId"/> の子の <paramref name="exeName"/> が現れるまで待つ。</summary>
    public static int WaitForSingle(int parentId, string exeName, TimeSpan timeout)
    {
        var deadline = DateTime.UtcNow + timeout;
        while (DateTime.UtcNow < deadline)
        {
            var found = Find(parentId, exeName);
            if (found.Count > 0)
            {
                return found[0];
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{exeName} が {timeout.TotalSeconds} 秒以内に現れなかった（親 {parentId}）");
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct ProcessEntry32
    {
        public uint Size;
        public uint Usage;
        public uint ProcessId;
        public UIntPtr DefaultHeapId;
        public uint ModuleId;
        public uint Threads;
        public uint ParentProcessId;
        public int PriorityClassBase;
        public uint Flags;

        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)]
        public string ExeFile;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr CreateToolhelp32Snapshot(uint flags, uint processId);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool Process32First(IntPtr snapshot, ref ProcessEntry32 entry);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool Process32Next(IntPtr snapshot, ref ProcessEntry32 entry);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CloseHandle(IntPtr handle);
}
