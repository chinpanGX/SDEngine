using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Playback;

/// <summary>PlayerPrefs を消す前の確認。</summary>
public interface IClearPlayerPrefsPrompt
{
    /// <summary>偽なら何も消さない。</summary>
    bool Confirm();
}

/// <summary>
/// Edit メニューの Clear All PlayerPrefs。確認のあと、ランタイムにつながっていれば命令を送り、いなければファイルを消す。
/// 値はランタイムのメモリーにもある。ファイルだけを消すと、生きているランタイムが終わるときに書き戻す。
/// そのため、つながっていないのにプロセスが生きているときは、つながるか終わるまで待ち、もう一度消す。
/// </summary>
public sealed class ClearPlayerPrefsCommand
{
    private const string FileName = "PlayerPrefs.json";

    private readonly RuntimeConnectionManager _connection;
    private readonly string? _projectRoot;
    private readonly string? _localLowRoot;
    private readonly IClearPlayerPrefsPrompt _prompt;
    private readonly LogStore _logs;
    private bool _isWaiting;

    /// <param name="projectRoot">開いているプロジェクトの根。</param>
    /// <param name="localLowRoot"><see cref="PersistentDataPath.FindLocalLow"/> の値。テストは一時のフォルダを渡す。</param>
    public ClearPlayerPrefsCommand(
        RuntimeConnectionManager connection, string? projectRoot, string? localLowRoot, IClearPlayerPrefsPrompt prompt, LogStore logs)
    {
        _connection = connection;
        _projectRoot = projectRoot;
        _localLowRoot = localLowRoot;
        _prompt = prompt;
        _logs = logs;
        Command = new RelayCommand(Execute);
        connection.StateChanged += _ => Retry();
        connection.StopInfoChanged += Retry;
    }

    /// <summary>いつでも使える。再生中でも使える。</summary>
    public ICommand Command { get; }

    private void Execute()
    {
        if (!_prompt.Confirm())
        {
            return;
        }
        // 接続は、確認のあとに調べる。確認を出しているあいだに切れることがある。
        // 初期化の途中は、つながっていないとみなす。初期化に失敗すると、送った命令が処理されない。
        if (_connection.State == ConnectionState.Connected && Send() != SendResult.NotConnected)
        {
            return;
        }
        // プロセスを調べてから消す。逆の順では、消したあと、調べる前にランタイムが値を書いて終わると、戻ったファイルが残る。
        if (_connection.Process is { HasExited: false })
        {
            _isWaiting = true;
        }
        DeleteFile();
    }

    private void Retry()
    {
        if (!_isWaiting)
        {
            return;
        }
        var state = _connection.State;
        if (state == ConnectionState.Connected)
        {
            // NotConnected は、切断の通知がまだ届いていないとき。止まってプロセスが終わるのを待つ。
            _isWaiting = Send() == SendResult.NotConnected;
        }
        else if (state == ConnectionState.Stopped && _connection.Process is not { HasExited: false })
        {
            _isWaiting = false;
            DeleteFile();
        }
    }

    // QueueFull では、ファイルを消さない。生きているランタイムが書き戻すため。
    private SendResult Send()
    {
        var result = _connection.Channel.Send(Envelope.Create(EnvelopeKind.Command, ClearPlayerPrefs.MessageType, new ClearPlayerPrefs()));
        if (result == SendResult.QueueFull)
        {
            _logs.AddEditorEntry(LogLevel.Error, "PlayerPrefs を消せなかった。ランタイムへの送信が詰まっている。もう一度実行してください。");
        }
        return result;
    }

    private void DeleteFile()
    {
        // 会社名や製品名が変わっていることがあるので、毎回求め直す。
        var folder = PersistentDataPath.Resolve(_projectRoot, _connection.RuntimeArguments, _localLowRoot);
        if (folder is null)
        {
            return;
        }
        var path = Path.Combine(folder, FileName);
        try
        {
            File.Delete(path);
        }
        catch (DirectoryNotFoundException)
        {
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            _logs.AddEditorEntry(LogLevel.Error, $"PlayerPrefs のファイルを消せなかった: {path}: {exception.Message}");
        }
    }
}
