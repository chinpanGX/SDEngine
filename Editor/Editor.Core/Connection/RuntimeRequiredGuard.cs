using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// ランタイムの協力が要る操作（モデルの配置、深度からのピッキングなど）のコマンドを、ランタイムが止まっている間は使えなくし、
/// 「ランタイムを起動してください」を出す（U-12）。データの編集、保存、Undo は、このガードを通さないので、止まっていても使える。
/// </summary>
public sealed class RuntimeRequiredGuard : IDisposable
{
    /// <summary>止まっている間に出す文。</summary>
    public const string Message = "ランタイムを起動してください";

    private readonly RuntimeConnectionManager _manager;
    private readonly List<RelayCommand> _commands = [];

    public RuntimeRequiredGuard(RuntimeConnectionManager manager)
    {
        _manager = manager;
        _manager.StateChanged += OnStateChanged;
    }

    /// <summary>ランタイムの協力が要る操作を、いま使えるか（つながっているか）。</summary>
    public bool IsAvailable => _manager.State == ConnectionState.Connected;

    /// <summary>使えない操作を求められたとき（<see cref="Message"/> を出すため）。</summary>
    public event Action<string>? NoticeRaised;

    /// <summary>
    /// ランタイムの協力が要るコマンドを作る。止まっている間は <c>CanExecute</c> が false。
    /// それでも <c>Execute</c> を呼ばれたときは、何もせず <see cref="NoticeRaised"/> を起こす（メニューから、無効の項目を押された場合）。
    /// </summary>
    public ICommand CreateCommand(Action execute)
    {
        var command = new RelayCommand(
            () =>
            {
                if (IsAvailable)
                {
                    execute();
                }
                else
                {
                    NoticeRaised?.Invoke(Message);
                }
            },
            () => IsAvailable);
        _commands.Add(command);
        return command;
    }

    /// <summary>
    /// 呼ぶ側の操作（作成メニューの配置など）が、先にこれを呼んで、ランタイムが要る処理に進めるかを確かめる。
    /// 進めないときは <see cref="Message"/> を出す。
    /// </summary>
    public bool TryRequire()
    {
        if (IsAvailable)
        {
            return true;
        }
        NoticeRaised?.Invoke(Message);
        return false;
    }

    public void Dispose()
    {
        _manager.StateChanged -= OnStateChanged;
    }

    private void OnStateChanged(ConnectionState state)
    {
        foreach (var command in _commands)
        {
            command.NotifyCanExecuteChanged();
        }
    }
}
