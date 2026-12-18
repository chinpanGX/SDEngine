using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Scripts;

namespace SDEngine.Editor.Core.Console;

/// <summary>
/// Console パネルの ViewModel。ログの一覧、種類ごとの絞り込みと件数、Collapse、Clear、選んだログの詳細。
/// ログの数に上限は置かない。UI スレッドだけで使う。パネルの ViewModel として登録され、
/// <see cref="Attach"/> で <see cref="LogStore"/> につなぐ。
/// </summary>
[EditorPanel(PanelIds.Console, "Console")]
public sealed partial class ConsoleViewModel : ObservableObject
{
    private readonly List<ConsoleEntryViewModel> _all = [];                       // 届いた順、1 件 1 行
    private readonly List<ConsoleEntryViewModel> _groups = [];                    // Collapse 用。最初に届いた順
    private readonly Dictionary<(LogLevel, string), ConsoleEntryViewModel> _groupByKey = [];
    private readonly List<ConsoleEntryViewModel> _buildErrors = [];               // 最後のビルドのエラー。Clear では消さない
    private LogStore? _attached;

    [ObservableProperty]
    private bool _showInfo = true;

    [ObservableProperty]
    private bool _showWarning = true;

    [ObservableProperty]
    private bool _showError = true;

    [ObservableProperty]
    private bool _isCollapsed;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(DetailText))]
    private ConsoleEntryViewModel? _selectedEntry;

    public ConsoleViewModel()
    {
        ClearCommand = new RelayCommand(Clear);
    }

    /// <summary>表示する行。絞り込みと Collapse の結果。</summary>
    public ObservableCollection<ConsoleEntryViewModel> VisibleEntries { get; } = [];

    /// <summary>種類ごとの件数。絞り込みや Collapse によらず、全体の数。</summary>
    [ObservableProperty]
    private int _infoCount;

    [ObservableProperty]
    private int _warningCount;

    [ObservableProperty]
    private int _errorCount;

    public IRelayCommand ClearCommand { get; }

    /// <summary>選んだログの全文。選んでいなければ空。</summary>
    public string DetailText => SelectedEntry?.Message ?? "";

    public void Add(LogEntry entry)
    {
        AddRange([entry]);
    }

    /// <summary>まとめて足す（<c>LogBatch</c> は 1 回に 256 件まで）。</summary>
    public void AddRange(IEnumerable<LogEntry> entries)
    {
        foreach (var entry in entries)
        {
            var row = new ConsoleEntryViewModel(entry);
            _all.Add(row);
            CountUp(row.Level);

            if (!IsCollapsed)
            {
                if (IsShown(row.Level))
                {
                    VisibleEntries.Add(row);
                }
                continue;
            }

            if (_groupByKey.TryGetValue((row.Level, row.Message), out var group))
            {
                group.Count++;
            }
            else
            {
                group = new ConsoleEntryViewModel(entry);
                _groupByKey.Add((row.Level, row.Message), group);
                _groups.Add(group);
                if (IsShown(row.Level))
                {
                    VisibleEntries.Add(group);
                }
            }
        }
    }

    /// <summary>
    /// スクリプトのビルドの結果を出す。前のビルドエラーを消し、この結果のビルドエラーを Error で 1 件ずつ出す。
    /// ビルドエラーは Clear で消えず、Collapse でも畳まない。一覧では、ほかのログより前に出す。
    /// </summary>
    /// <param name="projectDir">ファイルを相対パスにするときの基準（プロジェクトのフォルダ）。</param>
    public void ApplyBuildResult(ScriptBuildResult result, string projectDir)
    {
        ErrorCount -= _buildErrors.Count;
        _buildErrors.Clear();
        var now = DateTimeOffset.Now;
        foreach (var error in result.Errors)
        {
            // cl はフルパスを出すことも、出さないこともある。フルパスのときだけプロジェクトからの相対にする。
            var relative = Path.IsPathFullyQualified(error.File)
                ? Path.GetRelativePath(projectDir, error.File)
                : error.File;
            var entry = new LogEntry(LogLevel.Error, now, BuildErrorCategory, error.Message, relative, error.Line);
            _buildErrors.Add(ConsoleEntryViewModel.ForBuildError(entry));
        }
        ErrorCount += _buildErrors.Count;
        Rebuild();
    }

    private const string BuildErrorCategory = "ScriptBuild";

    /// <summary>
    /// <see cref="LogStore"/> につなぐ。それまでのログを足し、以後に足されるログも受ける。
    /// つなぐのは 1 回だけ。
    /// </summary>
    public void Attach(LogStore store)
    {
        if (_attached is not null)
        {
            throw new InvalidOperationException("LogStore には 1 回だけつなげる。");
        }
        _attached = store;
        AddRange(store.Entries);
        store.EntryAdded += Add;
    }

    partial void OnShowInfoChanged(bool value) => Rebuild();

    partial void OnShowWarningChanged(bool value) => Rebuild();

    partial void OnShowErrorChanged(bool value) => Rebuild();

    partial void OnIsCollapsedChanged(bool value)
    {
        _groups.Clear();
        _groupByKey.Clear();
        if (value)
        {
            // 元の行は 1 件 1 行のまま持ち、畳んだ行は新しく作る（最初に届いた位置、回数つき）。
            var map = new Dictionary<(LogLevel, string), ConsoleEntryViewModel>();
            foreach (var row in _all)
            {
                if (map.TryGetValue((row.Level, row.Message), out var group))
                {
                    group.Count++;
                }
                else
                {
                    group = new ConsoleEntryViewModel(row.Entry);
                    map.Add((row.Level, row.Message), group);
                    _groups.Add(group);
                }
            }
            foreach (var pair in map)
            {
                _groupByKey.Add(pair.Key, pair.Value);
            }
        }
        Rebuild();
    }

    private void Clear()
    {
        _all.Clear();
        _groups.Clear();
        _groupByKey.Clear();
        InfoCount = 0;
        WarningCount = 0;
        ErrorCount = _buildErrors.Count;
        SelectedEntry = null;
        Rebuild();
    }

    private void Rebuild()
    {
        var source = IsCollapsed ? _groups : _all;
        VisibleEntries.Clear();
        foreach (var row in _buildErrors.Concat(source))
        {
            if (IsShown(row.Level))
            {
                VisibleEntries.Add(row);
            }
        }
        if (SelectedEntry is not null && !VisibleEntries.Contains(SelectedEntry))
        {
            SelectedEntry = null;
        }
    }

    private bool IsShown(LogLevel level)
    {
        return level switch
        {
            LogLevel.Warning => ShowWarning,
            LogLevel.Error => ShowError,
            _ => ShowInfo,
        };
    }

    private void CountUp(LogLevel level)
    {
        switch (level)
        {
            case LogLevel.Warning:
                WarningCount++;
                break;
            case LogLevel.Error:
                ErrorCount++;
                break;
            default:
                InfoCount++;
                break;
        }
    }
}
