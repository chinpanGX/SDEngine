using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using System.Text;
using Microsoft.Win32;
using SDEngine.Editor.Core.Platform;

namespace SDEngine.Editor.Platform;

/// <summary>1 つのボリュームの、ごみ箱の設定。</summary>
/// <param name="MaxBytes">ごみ箱に入る大きさの上限。</param>
/// <param name="DeletesImmediately">ごみ箱を使わず、すぐに消す設定か。</param>
public readonly record struct RecycleBinSettings(long MaxBytes, bool DeletesImmediately);

/// <summary>
/// Windows のごみ箱へ送る（<c>IFileOperation</c>）。ごみ箱に入らず完全に消えるものは、送らずに失敗にする。
/// 項目ごとに止められない <c>SHFileOperationW</c> は使わない。
/// </summary>
/// <param name="readSettings">ボリュームの名前（<c>\\?\Volume{GUID}\</c>）から設定を引く。読めないときは null を返す。省くとレジストリを読む。</param>
public sealed class ShellRecycleBin(Func<string, RecycleBinSettings?>? readSettings = null) : IRecycleBin
{
    private const int Ok = 0;
    private const int Abort = unchecked((int)0x80004004);

    // TSF_DELETE_RECYCLE_IF_POSSIBLE
    private const uint RecycleIfPossible = 0x80;

    // FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE | FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_WANTNUKEWARNING。
    // 最後の 1 つは、下の検査で見つけられない完全な削除への備え。付けないと、確認なしで消える。
    private const uint OperationFlags = 0x80000 | 0x100000 | 0x40 | 0x10 | 0x400 | 0x4 | 0x4000;

    private const string ExplorerKey = @"Software\Microsoft\Windows\CurrentVersion\Explorer\BitBucket\Volume\";
    private const string PolicyKey = @"Software\Microsoft\Windows\CurrentVersion\Policies\Explorer";
    private const string VolumePrefix = @"\\?\Volume";

    private readonly Func<string, RecycleBinSettings?> _readSettings = readSettings ?? ReadRegistry;

    public void Send(IReadOnlyList<string> fullPaths)
    {
        try
        {
            RequireRecyclable(fullPaths);
            Recycle(fullPaths);
        }
        catch (Exception exception) when (exception is UnauthorizedAccessException or SecurityException or COMException or InvalidCastException)
        {
            throw new IOException(exception.Message, exception);
        }
    }

    /// <summary>項目を消す直前の答え。ごみ箱に入らない項目（完全に消えるもの）は止める。</summary>
    /// <param name="flags">シェルが渡す <c>TRANSFER_SOURCE_FLAGS</c>。</param>
    public static int PreDeleteResult(uint flags)
    {
        return (flags & RecycleIfPossible) != 0 ? Ok : Abort;
    }

    // シェルは、ごみ箱より大きいものにも「ごみ箱に入る」の印を付けて渡してくるので、大きさは送る前に調べる。
    private void RequireRecyclable(IReadOnlyList<string> fullPaths)
    {
        foreach (var group in fullPaths.GroupBy(VolumeOf, StringComparer.OrdinalIgnoreCase))
        {
            if (_readSettings(group.Key) is not { } settings)
            {
                throw new IOException($"ごみ箱の設定を読めない: {group.First()}");
            }
            if (settings.DeletesImmediately)
            {
                throw new IOException($"ごみ箱を使わない設定になっている: {group.First()}");
            }
            // 合計で比べる。1 つずつ比べると、先に入れたものがごみ箱から押し出されて消える。
            if (group.Sum(SizeOf) > settings.MaxBytes)
            {
                throw new IOException($"ごみ箱の大きさを超える: {group.First()}");
            }
        }
    }

    private static string VolumeOf(string fullPath)
    {
        var mount = new StringBuilder(fullPath.Length + 2);
        var volume = new StringBuilder(64);
        if (!GetVolumePathNameW(fullPath, mount, (uint)mount.Capacity) || !GetVolumeNameForVolumeMountPointW(mount.ToString(), volume, (uint)volume.Capacity))
        {
            throw new IOException($"ごみ箱の無い場所にある: {fullPath}");
        }
        return volume.ToString();
    }

    private static long SizeOf(string fullPath)
    {
        return Directory.Exists(fullPath)
            ? new DirectoryInfo(fullPath).EnumerateFiles("*", SearchOption.AllDirectories).Sum(file => file.Length)
            : new FileInfo(fullPath).Length;
    }

    private static RecycleBinSettings? ReadRegistry(string volume)
    {
        if (!volume.StartsWith(VolumePrefix, StringComparison.OrdinalIgnoreCase))
        {
            return null;
        }
        using var key = Registry.CurrentUser.OpenSubKey(ExplorerKey + volume[VolumePrefix.Length..].TrimEnd('\\'));
        if (key?.GetValue("MaxCapacity") is not int megabytes)
        {
            return null;
        }
        var immediately = IsSet(key, "NukeOnDelete") || HasNoRecyclePolicy(Registry.CurrentUser) || HasNoRecyclePolicy(Registry.LocalMachine);
        return new RecycleBinSettings((uint)megabytes * 1024L * 1024L, immediately);
    }

    private static bool HasNoRecyclePolicy(RegistryKey root)
    {
        using var key = root.OpenSubKey(PolicyKey);
        return key is not null && IsSet(key, "NoRecycleFiles");
    }

    private static bool IsSet(RegistryKey key, string name)
    {
        return key.GetValue(name) is int value && value != 0;
    }

    private static void Recycle(IReadOnlyList<string> fullPaths)
    {
        var operation = (IFileOperation)new FileOperation();
        try
        {
            Check(operation.SetOperationFlags(OperationFlags));
            var sink = new RecycleOnlySink();
            foreach (var path in fullPaths)
            {
                var id = typeof(IShellItem).GUID;
                Check(SHCreateItemFromParsingName(path, IntPtr.Zero, ref id, out var item));
                try
                {
                    Check(operation.DeleteItem(item, sink));
                }
                finally
                {
                    Marshal.ReleaseComObject(item);
                }
            }
            Check(operation.PerformOperations());
            Check(operation.GetAnyOperationsAborted(out var aborted));
            if (aborted)
            {
                throw new IOException("ごみ箱に入らないものがあったので、途中で止めた");
            }
        }
        finally
        {
            Marshal.ReleaseComObject(operation);
        }
    }

    private static void Check(int result)
    {
        if (result < 0)
        {
            throw new IOException($"シェルが失敗を返した（0x{result:X8}）: {Marshal.GetExceptionForHR(result)?.Message}", result);
        }
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetVolumePathNameW(string fileName, StringBuilder volumePathName, uint bufferLength);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetVolumeNameForVolumeMountPointW(string mountPoint, StringBuilder volumeName, uint bufferLength);

    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern int SHCreateItemFromParsingName(string path, IntPtr bindContext, ref Guid interfaceId, out IShellItem item);

    [ComImport]
    [Guid("3ad05575-8857-4850-9277-11b85bdb8e09")]
    private class FileOperation;

    // 中のメソッドは呼ばない。型だけを渡す。
    [ComImport]
    [Guid("43826d1e-e718-42ee-bc55-a1e261c37bfe")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IShellItem;

    // メソッドの並びは COM の表の順。使わないものも、位置を合わせるために要る。
    [ComImport]
    [Guid("947aab5f-0a5c-4c13-b4d6-4bf7836fc9f8")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IFileOperation
    {
        [PreserveSig] int Advise(IFileOperationProgressSink sink, out uint cookie);

        [PreserveSig] int Unadvise(uint cookie);

        [PreserveSig] int SetOperationFlags(uint flags);

        [PreserveSig] int SetProgressMessage([MarshalAs(UnmanagedType.LPWStr)] string message);

        [PreserveSig] int SetProgressDialog(IntPtr dialog);

        [PreserveSig] int SetProperties(IntPtr properties);

        [PreserveSig] int SetOwnerWindow(IntPtr owner);

        [PreserveSig] int ApplyPropertiesToItem(IShellItem item);

        [PreserveSig] int ApplyPropertiesToItems(IntPtr items);

        [PreserveSig] int RenameItem(IShellItem item, [MarshalAs(UnmanagedType.LPWStr)] string newName, IFileOperationProgressSink? sink);

        [PreserveSig] int RenameItems(IntPtr items, [MarshalAs(UnmanagedType.LPWStr)] string newName);

        [PreserveSig] int MoveItem(IShellItem item, IShellItem folder, [MarshalAs(UnmanagedType.LPWStr)] string? newName, IFileOperationProgressSink? sink);

        [PreserveSig] int MoveItems(IntPtr items, IShellItem folder);

        [PreserveSig] int CopyItem(IShellItem item, IShellItem folder, [MarshalAs(UnmanagedType.LPWStr)] string? newName, IFileOperationProgressSink? sink);

        [PreserveSig] int CopyItems(IntPtr items, IShellItem folder);

        // 引数を IUnknown で宣言すると、アクセス違反でプロセスが落ちる。
        [PreserveSig] int DeleteItem(IShellItem item, IFileOperationProgressSink? sink);

        [PreserveSig] int DeleteItems(IntPtr items);

        [PreserveSig] int NewItem(
            IShellItem folder, uint attributes, [MarshalAs(UnmanagedType.LPWStr)] string name,
            [MarshalAs(UnmanagedType.LPWStr)] string? templateName, IFileOperationProgressSink? sink);

        [PreserveSig] int PerformOperations();

        [PreserveSig] int GetAnyOperationsAborted([MarshalAs(UnmanagedType.Bool)] out bool aborted);
    }

    // シェルが呼ぶ側。項目は使わないので、IntPtr で受ける（参照の数を変えない）。
    [ComImport]
    [Guid("04b0f1a7-9490-44bc-96e1-4296a31252e2")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IFileOperationProgressSink
    {
        [PreserveSig] int StartOperations();

        [PreserveSig] int FinishOperations(int result);

        [PreserveSig] int PreRenameItem(uint flags, IntPtr item, IntPtr newName);

        [PreserveSig] int PostRenameItem(uint flags, IntPtr item, IntPtr newName, int result, IntPtr created);

        [PreserveSig] int PreMoveItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName);

        [PreserveSig] int PostMoveItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName, int result, IntPtr created);

        [PreserveSig] int PreCopyItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName);

        [PreserveSig] int PostCopyItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName, int result, IntPtr created);

        [PreserveSig] int PreDeleteItem(uint flags, IntPtr item);

        [PreserveSig] int PostDeleteItem(uint flags, IntPtr item, int result, IntPtr created);

        [PreserveSig] int PreNewItem(uint flags, IntPtr folder, IntPtr newName);

        [PreserveSig] int PostNewItem(uint flags, IntPtr folder, IntPtr newName, IntPtr templateName, uint attributes, int result, IntPtr created);

        [PreserveSig] int UpdateProgress(uint total, uint soFar);

        [PreserveSig] int ResetTimer();

        [PreserveSig] int PauseTimer();

        [PreserveSig] int ResumeTimer();
    }

    private sealed class RecycleOnlySink : IFileOperationProgressSink
    {
        public int StartOperations() => Ok;

        public int FinishOperations(int result) => Ok;

        public int PreRenameItem(uint flags, IntPtr item, IntPtr newName) => Ok;

        public int PostRenameItem(uint flags, IntPtr item, IntPtr newName, int result, IntPtr created) => Ok;

        public int PreMoveItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName) => Ok;

        public int PostMoveItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName, int result, IntPtr created) => Ok;

        public int PreCopyItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName) => Ok;

        public int PostCopyItem(uint flags, IntPtr item, IntPtr folder, IntPtr newName, int result, IntPtr created) => Ok;

        public int PreDeleteItem(uint flags, IntPtr item) => PreDeleteResult(flags);

        public int PostDeleteItem(uint flags, IntPtr item, int result, IntPtr created) => Ok;

        public int PreNewItem(uint flags, IntPtr folder, IntPtr newName) => Ok;

        public int PostNewItem(uint flags, IntPtr folder, IntPtr newName, IntPtr templateName, uint attributes, int result, IntPtr created) => Ok;

        public int UpdateProgress(uint total, uint soFar) => Ok;

        public int ResetTimer() => Ok;

        public int PauseTimer() => Ok;

        public int ResumeTimer() => Ok;
    }
}
