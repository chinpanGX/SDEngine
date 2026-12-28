using System.IO;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>
/// ランタイムの偽物。メモリ上の待ち受け（<see cref="Endpoint"/>）と、起動の偽物（<see cref="Launcher"/>）の対。
/// ランタイムが送るメッセージを、<c>Send...</c> で順に起こす。
/// </summary>
public sealed class FakeRuntime
{
    public FakeRuntime()
    {
        Endpoint = new FakeEndpoint();
        Launcher = new FakeLauncher();
    }

    public FakeEndpoint Endpoint { get; }

    public FakeLauncher Launcher { get; }

    /// <summary>
    /// 接続して <c>Hello</c> を送る。<paramref name="matchingHashes"/> が false のときは、エディタが断ったことにする
    /// （<c>HelloReject</c> と <see cref="IRuntimeEndpoint.HandshakeRejected"/>）。
    /// </summary>
    public void SendHello(bool matchingHashes)
    {
        Endpoint.RaiseConnected();
        if (matchingHashes)
        {
            Endpoint.RaiseMessage(Envelope.Create(EnvelopeKind.Event, Hello.MessageType, new Hello()));
        }
        else
        {
            Endpoint.RaiseHandshakeRejected(HelloRejectCode.SchemaMismatch, "Runtime version mismatch. Rebuild Runtime.");
            Endpoint.RaiseDisconnected();
        }
    }

    public void SendInitProgress(string stage = "Device", int percent = -1)
    {
        Endpoint.RaiseMessage(Envelope.Create(EnvelopeKind.Event, InitProgress.MessageType, new InitProgress { Stage = stage, Percent = percent }));
    }

    public void SendRuntimeReady()
    {
        Endpoint.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
    }

    /// <summary>全体送りの完了。まだ無いので、何もしない。</summary>
    public void CompleteInitialSync()
    {
    }
}

public sealed class FakeEndpoint : IRuntimeEndpoint
{
    private readonly List<Envelope> _sent = [];

    public int Port { get; } = 49152;

    public bool IsStarted { get; private set; }

    public bool IsDisposed { get; private set; }

    public bool IsConnected { get; private set; }

    public IReadOnlyList<Envelope> SentEnvelopes => _sent;

    public event Action? Connected;

    public event Action? Disconnected;

    public event Action<Envelope>? MessageReceived;

    public event Action<HelloRejectCode, string>? HandshakeRejected;

    /// <summary>値があれば、次の <see cref="Send"/> は、送らずにこの値を返す。1 回で null に戻る。</summary>
    public SendResult? NextSendResult { get; set; }

    public void Start() => IsStarted = true;

    public SendResult Send(Envelope envelope)
    {
        if (NextSendResult is { } result)
        {
            NextSendResult = null;
            return result;
        }
        if (!IsConnected)
        {
            return SendResult.NotConnected;
        }
        _sent.Add(envelope);
        return SendResult.Sent;
    }

    public void Dispose() => IsDisposed = true;

    public void RaiseConnected()
    {
        IsConnected = true;
        Connected?.Invoke();
    }

    public void RaiseDisconnected()
    {
        IsConnected = false;
        Disconnected?.Invoke();
    }

    public void RaiseMessage(Envelope envelope) => MessageReceived?.Invoke(envelope);

    public void RaiseHandshakeRejected(HelloRejectCode code, string message) => HandshakeRejected?.Invoke(code, message);
}

public sealed class FakeLauncher : IRuntimeProcessLauncher
{
    public List<RuntimeLaunchRequest> Requests { get; } = [];

    public FakeProcess? Process { get; private set; }

    /// <summary>true にすると、<see cref="Start"/> が失敗する（Runtime.exe が無いとき）。</summary>
    public bool FailToStart { get; set; }

    public IRuntimeProcess Start(RuntimeLaunchRequest request)
    {
        if (FailToStart)
        {
            throw new FileNotFoundException("Runtime.exe が見つからない");
        }
        Requests.Add(request);
        Process = new FakeProcess();
        return Process;
    }
}

public sealed class FakeProcess : IRuntimeProcess
{
    public int Id => 4321;

    private bool _hasExited;

    /// <summary>値があれば、次に <see cref="HasExited"/> を読んだとき、値を返す前に 1 回呼ぶ。読んでいる最中にプロセスが終わる形を作る。</summary>
    public Action? BeforeNextHasExited { get; set; }

    public bool HasExited
    {
        get
        {
            var before = BeforeNextHasExited;
            BeforeNextHasExited = null;
            before?.Invoke();
            return _hasExited;
        }
    }

    public bool WasKilled { get; private set; }

    public event Action<int>? Exited;

    public bool WaitForExit(TimeSpan timeout) => _hasExited;

    public void Kill()
    {
        WasKilled = true;
        Exit(-1);
    }

    /// <summary>ランタイムが自分で終わったことにする。</summary>
    public void Exit(int exitCode)
    {
        if (_hasExited)
        {
            return;
        }
        _hasExited = true;
        Exited?.Invoke(exitCode);
    }

    public void Dispose()
    {
    }
}
