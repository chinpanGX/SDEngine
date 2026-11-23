namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// <see cref="FileSystemWatcher"/> でフォルダ（サブフォルダを含む）を見張る <see cref="IFileChangeSource"/>。
/// 保存の仕方（直接書く、別名で書いて入れ替える）によって届く種類と回数が違い、書いている途中の通知も来るので、
/// 通知が途切れてから <c>debounce</c> 待ち、同じパスの変更を 1 つにして、UI スレッド（<c>context</c>）で渡す。
/// </summary>
public sealed class FileSystemChangeSource : IFileChangeSource
{
    private readonly FileSystemWatcher _watcher;
    private readonly SynchronizationContext? _context;
    private readonly TimeSpan _debounce;
    private readonly Lock _gate = new();
    private readonly List<FileChange> _pending = [];
    private readonly Timer _timer;
    private bool _disposed;

    /// <param name="folder">見張るフォルダ（絶対パス）。</param>
    /// <param name="context">受け手を呼ぶスレッド。無いときは、監視のスレッドで直接呼ぶ。</param>
    /// <param name="debounce">通知が途切れてから待つ時間（暫定値（案）50 ミリ秒。1 秒以内の反映に収めるため短くした）。</param>
    public FileSystemChangeSource(string folder, SynchronizationContext? context = null, TimeSpan? debounce = null)
    {
        _context = context;
        _debounce = debounce ?? TimeSpan.FromMilliseconds(50);
        _timer = new Timer(_ => Flush(), null, Timeout.Infinite, Timeout.Infinite);
        _watcher = new FileSystemWatcher(folder)
        {
            IncludeSubdirectories = true,
            NotifyFilter = NotifyFilters.FileName | NotifyFilters.DirectoryName | NotifyFilters.LastWrite | NotifyFilters.Size,
            // 既定の 8 KB は、大量のファイルを一度に変えるとあふれる。
            InternalBufferSize = 64 * 1024,
        };
        _watcher.Created += (_, e) => Add(e.FullPath, FileChangeKind.Created);
        _watcher.Changed += (_, e) => Add(e.FullPath, FileChangeKind.Changed);
        _watcher.Deleted += (_, e) => Add(e.FullPath, FileChangeKind.Deleted);
        _watcher.Renamed += (_, e) =>
        {
            Add(e.OldFullPath, FileChangeKind.Deleted);
            Add(e.FullPath, FileChangeKind.Created);
        };
        // あふれたら、何が変わったか分からない。呼び出し側が全体を読み直せるよう、根のフォルダの変更として知らせる。
        _watcher.Error += (_, _) => Add(folder, FileChangeKind.Changed);
        _watcher.EnableRaisingEvents = true;
    }

    public event Action<IReadOnlyList<FileChange>>? Changed;

    private void Add(string fullPath, FileChangeKind kind)
    {
        lock (_gate)
        {
            if (_disposed)
            {
                return;
            }
            // 同じパスで、同じ種類の変更は 1 つにする。順番は変えない（作ってすぐ消した、などを区別するため）。
            var change = new FileChange(fullPath, kind);
            if (_pending.Count == 0 || _pending[^1] != change)
            {
                _pending.Add(change);
            }
            _timer.Change(_debounce, Timeout.InfiniteTimeSpan);
        }
    }

    private void Flush()
    {
        List<FileChange> batch;
        lock (_gate)
        {
            if (_disposed || _pending.Count == 0)
            {
                return;
            }
            batch = [.. _pending];
            _pending.Clear();
        }
        if (_context is null)
        {
            Changed?.Invoke(batch);
        }
        else
        {
            _context.Post(_ => Changed?.Invoke(batch), null);
        }
    }

    public void Dispose()
    {
        lock (_gate)
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
        }
        _watcher.Dispose();
        _timer.Dispose();
    }
}
