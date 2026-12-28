using System.IO;
using System.Windows.Input;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// Edit メニューの Clear All PlayerPrefs。保存のフォルダは、どのテストも一時のフォルダにする。
public sealed class ClearPlayerPrefsCommandTests
{
    [Fact]
    public void Ok_SendsOneCommand()
    {
        using var rig = new Rig();
        rig.Connect();
        rig.PlaceFile();
        var sentAtPrompt = -1;
        rig.Prompt.OnConfirm = () => sentAtPrompt = rig.SentCount;

        rig.Command.Execute(null);

        Assert.Equal(0, sentAtPrompt);
        Assert.Equal(1, rig.SentCount);
        Assert.True(File.Exists(rig.FilePath));
    }

    [Fact]
    public void Cancel_SendsNothing()
    {
        using var rig = new Rig();
        rig.Connect();
        rig.PlaceFile();
        rig.Prompt.Answer = false;

        rig.Command.Execute(null);

        Assert.Equal(1, rig.Prompt.Count);
        Assert.Equal(0, rig.SentCount);
        Assert.True(File.Exists(rig.FilePath));
    }

    [Fact]
    public void Disconnected_DeletesOnlyTheFile()
    {
        using var rig = new Rig();
        rig.PlaceFile();
        var save = Path.Combine(rig.DataFolder, "Saves", "a.json");
        Directory.CreateDirectory(Path.GetDirectoryName(save)!);
        File.WriteAllText(save, "{}");
        rig.Stop();
        Assert.True(rig.Command.CanExecute(null));

        rig.Command.Execute(null);

        Assert.Equal(0, rig.SentCount);
        Assert.False(File.Exists(rig.FilePath));
        Assert.True(File.Exists(save));
        Assert.Equal(0, rig.ErrorCount);
    }

    [Fact]
    public void Disconnected_CancelKeepsTheFile()
    {
        using var rig = new Rig();
        rig.PlaceFile();
        rig.Stop();
        rig.Prompt.Answer = false;

        rig.Command.Execute(null);

        Assert.Equal(1, rig.Prompt.Count);
        Assert.True(File.Exists(rig.FilePath));
    }

    [Fact]
    public void Disconnected_WhilePromptIsOpen_DeletesTheFile()
    {
        using var rig = new Rig();
        rig.Connect();
        rig.PlaceFile();
        rig.Prompt.OnConfirm = rig.Disconnect;

        rig.Command.Execute(null);

        Assert.Equal(0, rig.SentCount);
        Assert.False(File.Exists(rig.FilePath));
    }

    [Fact]
    public void Rejected_RuntimeWritesOnExit_DeletesAgain()
    {
        using var rig = new Rig();
        rig.Manager.Start();
        rig.Runtime.SendHello(false);
        Assert.Equal(ConnectionState.Stopped, rig.Manager.State);
        Assert.False(rig.Process.HasExited);
        rig.PlaceFile();

        rig.Command.Execute(null);
        Assert.False(File.Exists(rig.FilePath));

        rig.PlaceFile();
        rig.Process.Exit(0);
        Assert.False(File.Exists(rig.FilePath));
        Assert.Equal(0, rig.SentCount);
    }

    [Fact]
    public void Connecting_ThenConnected_SendsOneCommand()
    {
        using var rig = new Rig();
        rig.Manager.Start();
        rig.PlaceFile();

        rig.Command.Execute(null);
        rig.Command.Execute(null);
        Assert.Equal(0, rig.SentCount);
        Assert.False(File.Exists(rig.FilePath));

        rig.PlaceFile();
        rig.Runtime.SendHello(true);
        Assert.Equal(0, rig.SentCount);
        rig.Runtime.SendRuntimeReady();
        Assert.Equal(ConnectionState.Connected, rig.Manager.State);
        Assert.Equal(1, rig.SentCount);
    }

    [Fact]
    public void Connecting_ThenExits_DeletesAgain()
    {
        using var rig = new Rig();
        rig.Manager.Start();
        rig.PlaceFile();

        rig.Command.Execute(null);
        rig.PlaceFile();
        rig.Process.Exit(1);

        Assert.False(File.Exists(rig.FilePath));
        Assert.Equal(0, rig.SentCount);
    }

    [Fact]
    public void QueueFull_LogsAnErrorAndKeepsTheFile()
    {
        using var rig = new Rig();
        rig.Connect();
        rig.PlaceFile();
        rig.Runtime.Endpoint.NextSendResult = SendResult.QueueFull;

        rig.Command.Execute(null);
        Assert.Equal(1, rig.ErrorCount);
        Assert.Equal(0, rig.SentCount);
        Assert.True(File.Exists(rig.FilePath));

        rig.Disconnect();
        Assert.True(File.Exists(rig.FilePath));
        Assert.Equal(0, rig.SentCount);
    }

    [Fact]
    public void ConnectedButNotSent_DeletesNowAndAfterExit()
    {
        using var rig = new Rig();
        rig.Connect();
        Assert.False(rig.Process.HasExited);
        rig.PlaceFile();
        rig.Runtime.Endpoint.NextSendResult = SendResult.NotConnected;

        rig.Command.Execute(null);
        Assert.False(File.Exists(rig.FilePath));

        rig.PlaceFile();
        rig.Disconnect();
        Assert.False(File.Exists(rig.FilePath));
        Assert.Equal(0, rig.SentCount);
        Assert.Equal(0, rig.ErrorCount);
    }

    [Fact]
    public void Waiting_ConnectedButNotSent_KeepsWaiting()
    {
        using var rig = new Rig();
        rig.Manager.Start();
        rig.Command.Execute(null);
        rig.Runtime.SendHello(true);
        rig.Runtime.Endpoint.NextSendResult = SendResult.NotConnected;
        rig.Runtime.SendRuntimeReady();
        Assert.Null(rig.Runtime.Endpoint.NextSendResult);

        rig.PlaceFile();
        rig.Disconnect();

        Assert.False(File.Exists(rig.FilePath));
        Assert.Equal(0, rig.SentCount);
        Assert.Equal(0, rig.ErrorCount);
    }

    [Fact]
    public void Waiting_QueueFull_LogsAnErrorAndStopsWaiting()
    {
        using var rig = new Rig();
        rig.Manager.Start();
        rig.Command.Execute(null);
        rig.PlaceFile();
        rig.Runtime.SendHello(true);
        rig.Runtime.Endpoint.NextSendResult = SendResult.QueueFull;

        rig.Runtime.SendRuntimeReady();
        Assert.Equal(1, rig.ErrorCount);
        Assert.Equal(0, rig.SentCount);

        rig.Disconnect();
        Assert.True(File.Exists(rig.FilePath));
        Assert.Equal(0, rig.SentCount);
    }

    [Fact]
    public void Rejected_RuntimeExitsDuringOk_LeavesNoFile()
    {
        using var rig = new Rig();
        rig.Manager.Start();
        rig.Runtime.SendHello(false);
        rig.PlaceFile();
        var isCalled = false;
        var process = rig.Process;
        process.BeforeNextHasExited = () =>
        {
            isCalled = true;
            rig.PlaceFile();
            process.Exit(0);
        };

        rig.Command.Execute(null);

        Assert.True(isCalled);
        Assert.False(File.Exists(rig.FilePath));
    }

    [Fact]
    public void Disconnected_DoesNotDeleteLater()
    {
        using var rig = new Rig();
        rig.Stop();
        rig.Command.Execute(null);

        rig.PlaceFile();
        rig.Manager.Restart();
        rig.Runtime.SendHello(true);
        rig.Runtime.SendRuntimeReady();
        Assert.Equal(ConnectionState.Connected, rig.Manager.State);

        Assert.Equal(0, rig.SentCount);
        Assert.True(File.Exists(rig.FilePath));
    }

    [Fact]
    public void Disconnected_MissingFile_DoesNothing()
    {
        using var rig = new Rig();
        rig.Stop();

        Assert.False(Directory.Exists(rig.DataFolder));
        rig.Command.Execute(null);
        Directory.CreateDirectory(rig.DataFolder);
        rig.Command.Execute(null);

        Assert.Equal(2, rig.Prompt.Count);
        Assert.Equal(0, rig.ErrorCount);
    }

    [Fact]
    public void Disconnected_LockedFile_LogsAnError()
    {
        using var rig = new Rig();
        rig.PlaceFile();
        rig.Stop();

        using (new FileStream(rig.FilePath, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            rig.Command.Execute(null);
        }

        Assert.Equal(1, rig.ErrorCount);
        Assert.True(File.Exists(rig.FilePath));
    }

    [Theory]
    [InlineData("--null-render")]
    [InlineData("--test-mode")]
    [InlineData("--capture-lockstep")]
    [InlineData("--scene", "x")]
    [InlineData("--run-tests", "x")]
    [InlineData("--visual-item", "x")]
    public void AutomatedRun_KeepsTheRealFile(params string[] arguments)
    {
        using var rig = new Rig(arguments);
        rig.PlaceFile();
        rig.Stop();

        rig.Command.Execute(null);

        Assert.Equal(1, rig.Prompt.Count);
        Assert.True(File.Exists(rig.FilePath));
    }

    // 上のテストのファイルの場所が、引数の無い起動で消す場所と同じであること。
    [Fact]
    public void NormalRun_DeletesTheFileUnderLocalLow()
    {
        using var rig = new Rig([]);
        rig.PlaceFile();
        rig.Stop();

        rig.Command.Execute(null);

        Assert.False(File.Exists(rig.FilePath));
    }

    private sealed class FakePrompt : IClearPlayerPrefsPrompt
    {
        public bool Answer { get; set; } = true;

        public Action? OnConfirm { get; set; }

        public int Count { get; private set; }

        public bool Confirm()
        {
            Count++;
            OnConfirm?.Invoke();
            return Answer;
        }
    }

    /// <summary>偽のランタイムにつないだ、本物の接続とコマンド。</summary>
    private sealed class Rig : IDisposable
    {
        private readonly string _temp = Directory.CreateTempSubdirectory("sdengine-clear-prefs-").FullName;

        /// <param name="arguments">ランタイムの起動の引数。null なら、保存のフォルダを一時のフォルダに決める引数。</param>
        public Rig(string[]? arguments = null)
        {
            var projectRoot = Path.Combine(_temp, "Demo");
            var localLow = Path.Combine(_temp, "LocalLow");
            DataFolder = arguments is null ? Path.Combine(_temp, "data") : Path.Combine(localLow, "DefaultCompany", "Demo");
            Manager = new RuntimeConnectionManager(
                Runtime.Launcher, Runtime.Endpoint,
                options: new RuntimeConnectionOptions { RuntimeArguments = arguments ?? ["--persistent-data-dir", DataFolder] });
            Command = new ClearPlayerPrefsCommand(Manager, projectRoot, localLow, Prompt, Logs).Command;
        }

        public FakeRuntime Runtime { get; } = new();

        public RuntimeConnectionManager Manager { get; }

        public FakePrompt Prompt { get; } = new();

        public LogStore Logs { get; } = new();

        public ICommand Command { get; }

        public string DataFolder { get; }

        public string FilePath => Path.Combine(DataFolder, "PlayerPrefs.json");

        public FakeProcess Process => Runtime.Launcher.Process!;

        public int SentCount => Runtime.Endpoint.SentEnvelopes.Count(envelope => envelope.Type == ClearPlayerPrefs.MessageType);

        public int ErrorCount => Logs.Entries.Count(entry => entry.Level == LogLevel.Error);

        public void PlaceFile()
        {
            Directory.CreateDirectory(DataFolder);
            File.WriteAllText(FilePath, """{"a":{"int":1}}""");
        }

        public void Connect()
        {
            Manager.Start();
            Runtime.SendHello(true);
            Runtime.SendRuntimeReady();
            Assert.Equal(ConnectionState.Connected, Manager.State);
        }

        /// <summary>接続が切れ、プロセスも終わる。</summary>
        public void Disconnect()
        {
            Runtime.Endpoint.RaiseDisconnected();
            Process.Exit(0);
            Assert.Equal(ConnectionState.Stopped, Manager.State);
        }

        public void Stop()
        {
            Connect();
            Disconnect();
        }

        public void Dispose()
        {
            Manager.Dispose();
            Directory.Delete(_temp, recursive: true);
        }
    }
}
