using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// <c>Runtime.exe --editor 127.0.0.1:&lt;port&gt; --session &lt;token&gt; --editor-pid &lt;pid&gt;</c> を起動し、
/// ジョブオブジェクト（<c>KILL_ON_JOB_CLOSE</c>）に入れる（N-21-08）。エディタが突然落ちても、ランタイムが残らない。
/// </summary>
public sealed class RuntimeProcessLauncher : IRuntimeProcessLauncher
{
    // エディタのプロセスが生きているあいだ、閉じない（閉じるとランタイムが終わる）。
    private static readonly Lazy<KillOnCloseJob> s_job = new(KillOnCloseJob.Create);

    private readonly string _runtimeExePath;

    public RuntimeProcessLauncher(string runtimeExePath)
    {
        _runtimeExePath = runtimeExePath;
    }

    /// <summary>起動の引数。</summary>
    public static IReadOnlyList<string> BuildArguments(RuntimeLaunchRequest request)
    {
        List<string> arguments =
        [
            "--editor", $"127.0.0.1:{request.Port}",
            "--session", request.Session,
            "--editor-pid", request.EditorPid.ToString(CultureInfo.InvariantCulture),
            // エディタはもう待ち受けているが、念のため短く再試行させる。
            "--connect-retry", "5",
        ];
        arguments.AddRange(request.ExtraArguments);
        return arguments;
    }

    public IRuntimeProcess Start(RuntimeLaunchRequest request)
    {
        if (!File.Exists(_runtimeExePath))
        {
            throw new FileNotFoundException($"Runtime.exe が見つからない: {_runtimeExePath}", _runtimeExePath);
        }
        var startInfo = new ProcessStartInfo(_runtimeExePath)
        {
            UseShellExecute = false,
            WorkingDirectory = Path.GetDirectoryName(_runtimeExePath)!,
            // Runtime.exe はコンソールのアプリ。コンソールの窓が出ると、エディタに埋め込んだ Scene View（FR-SV-01）の上に重なる。
            // ログは LogBatch でエディタの Console に届く。単独の窓で動かす（--no-embed。ブレークポイントで止める開発用）ときだけ、コンソールを出す。
            CreateNoWindow = !request.ExtraArguments.Contains("--no-embed"),
        };
        foreach (var argument in BuildArguments(request))
        {
            startInfo.ArgumentList.Add(argument);
        }
        var process = Process.Start(startInfo) ?? throw new InvalidOperationException($"起動できない: {_runtimeExePath}");
        try
        {
            s_job.Value.Assign(process);
        }
        catch
        {
            process.Kill();
            process.Dispose();
            throw;
        }
        return new SystemRuntimeProcess(process);
    }

    private sealed class SystemRuntimeProcess : IRuntimeProcess
    {
        private readonly Process _process;

        public SystemRuntimeProcess(Process process)
        {
            _process = process;
            _process.EnableRaisingEvents = true;
            _process.Exited += OnExited;
        }

        public int Id => _process.Id;

        public bool HasExited => _process.HasExited;

        public event Action<int>? Exited;

        public bool WaitForExit(TimeSpan timeout) => _process.WaitForExit(timeout);

        public void Kill()
        {
            try
            {
                if (!_process.HasExited)
                {
                    _process.Kill(entireProcessTree: true);
                }
            }
            catch (Exception exception) when (exception is InvalidOperationException or Win32Exception or AggregateException)
            {
                // すでに終わっている。木の中の一部が先に終わっていると、Kill(entireProcessTree) は AggregateException（中身は Win32Exception）を投げる。
            }
        }

        public void Dispose()
        {
            _process.Exited -= OnExited;
            _process.Dispose();
        }

        private void OnExited(object? sender, EventArgs e)
        {
            Exited?.Invoke(_process.ExitCode);
        }
    }
}

/// <summary>
/// 閉じる（またはこのプロセスが終わる）と、入れたプロセスをすべて終わらせるジョブオブジェクト（<c>JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE</c>）。
/// OS の API は P/Invoke で呼ぶ（D-EDT-17 の (2)）。
/// </summary>
public sealed class KillOnCloseJob : IDisposable
{
    private const int JobObjectExtendedLimitInformation = 9;
    private const uint JobObjectLimitKillOnJobClose = 0x2000;

    private IntPtr _handle;

    private KillOnCloseJob(IntPtr handle)
    {
        _handle = handle;
    }

    /// <summary>ジョブオブジェクトを作る。</summary>
    /// <exception cref="PlatformNotSupportedException">Windows ではない。</exception>
    /// <exception cref="Win32Exception">作れない、または設定できない。</exception>
    public static KillOnCloseJob Create()
    {
        if (!OperatingSystem.IsWindows())
        {
            throw new PlatformNotSupportedException("ジョブオブジェクトは Windows だけ");
        }
        var handle = CreateJobObjectW(IntPtr.Zero, null);
        if (handle == IntPtr.Zero)
        {
            throw new Win32Exception(Marshal.GetLastWin32Error(), "ジョブオブジェクトを作れない");
        }

        var information = new JobObjectExtendedLimitInformationNative();
        information.BasicLimitInformation.LimitFlags = JobObjectLimitKillOnJobClose;
        var size = Marshal.SizeOf<JobObjectExtendedLimitInformationNative>();
        var buffer = Marshal.AllocHGlobal(size);
        try
        {
            Marshal.StructureToPtr(information, buffer, false);
            if (!SetInformationJobObject(handle, JobObjectExtendedLimitInformation, buffer, (uint)size))
            {
                var error = Marshal.GetLastWin32Error();
                CloseHandle(handle);
                throw new Win32Exception(error, "ジョブオブジェクトに KILL_ON_JOB_CLOSE を設定できない");
            }
        }
        finally
        {
            Marshal.FreeHGlobal(buffer);
        }
        return new KillOnCloseJob(handle);
    }

    /// <summary>プロセスをジョブに入れる。入れたプロセスの子も、入る。</summary>
    /// <exception cref="Win32Exception">入れられない。</exception>
    public void Assign(Process process)
    {
        ObjectDisposedException.ThrowIf(_handle == IntPtr.Zero, this);
        if (!AssignProcessToJobObject(_handle, process.Handle))
        {
            throw new Win32Exception(Marshal.GetLastWin32Error(), "プロセスをジョブオブジェクトに入れられない");
        }
    }

    /// <summary>閉じる。入っているプロセスは、OS が終わらせる。</summary>
    public void Dispose()
    {
        var handle = Interlocked.Exchange(ref _handle, IntPtr.Zero);
        if (handle != IntPtr.Zero)
        {
            CloseHandle(handle);
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct JobObjectBasicLimitInformationNative
    {
        public long PerProcessUserTimeLimit;
        public long PerJobUserTimeLimit;
        public uint LimitFlags;
        public UIntPtr MinimumWorkingSetSize;
        public UIntPtr MaximumWorkingSetSize;
        public uint ActiveProcessLimit;
        public UIntPtr Affinity;
        public uint PriorityClass;
        public uint SchedulingClass;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct IoCountersNative
    {
        public ulong ReadOperationCount;
        public ulong WriteOperationCount;
        public ulong OtherOperationCount;
        public ulong ReadTransferCount;
        public ulong WriteTransferCount;
        public ulong OtherTransferCount;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct JobObjectExtendedLimitInformationNative
    {
        public JobObjectBasicLimitInformationNative BasicLimitInformation;
        public IoCountersNative IoInfo;
        public UIntPtr ProcessMemoryLimit;
        public UIntPtr JobMemoryLimit;
        public UIntPtr PeakProcessMemoryUsed;
        public UIntPtr PeakJobMemoryUsed;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateJobObjectW(IntPtr attributes, string? name);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetInformationJobObject(IntPtr job, int informationClass, IntPtr information, uint length);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool CloseHandle(IntPtr handle);
}
