using System.Collections.Concurrent;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.UiTests.SceneView;

/// <summary>
/// 問い合わせ（<c>qry</c>）を <c>corr</c> を付けて送り、同じ <c>corr</c> の応答を待つ。統合テストが、エディタの代わりに
/// ランタイムへ問い合わせるために使う。受け取ったイベントは種類ごとに覚える。
/// </summary>
internal sealed class RuntimeQueryClient : IDisposable
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(10);

    private readonly IRuntimeChannel _channel;
    private readonly ConcurrentDictionary<long, TaskCompletionSource<Envelope>> _pending = new();
    private readonly ConcurrentQueue<Envelope> _events = new();
    private long _nextCorr;

    public RuntimeQueryClient(IRuntimeChannel channel)
    {
        _channel = channel;
        _channel.MessageReceived += OnMessage;
    }

    /// <summary>これまでに受け取ったイベントの、指定した型の本文（届いた順）。</summary>
    public IReadOnlyList<T> Events<T>(string messageType)
    {
        return _events.Where(envelope => envelope.Type == messageType).Select(envelope => envelope.ReadBody<T>()).ToList();
    }

    /// <summary>これまでに受け取ったイベントの種類の名前を、届いた順に返す。</summary>
    public List<string> EventTypesInOrder()
    {
        return [.. _events.Select(envelope => envelope.Type)];
    }

    public void Send<T>(EnvelopeKind kind, string type, T message)
        where T : notnull
    {
        var result = _channel.Send(Envelope.Create(kind, type, message));
        if (result != SendResult.Sent)
        {
            throw new InvalidOperationException($"{type} を送れない: {result}");
        }
    }

    public async Task<TResponse> AskAsync<TRequest, TResponse>(string type, TRequest message, TimeSpan? timeout = null)
        where TRequest : notnull
    {
        var corr = Interlocked.Increment(ref _nextCorr);
        var completion = new TaskCompletionSource<Envelope>(TaskCreationOptions.RunContinuationsAsynchronously);
        _pending[corr] = completion;
        var envelope = Envelope.Create(EnvelopeKind.Query, type, message) with { Corr = corr };
        var result = _channel.Send(envelope);
        if (result != SendResult.Sent)
        {
            _pending.TryRemove(corr, out _);
            throw new InvalidOperationException($"{type} を送れない: {result}");
        }
        var response = await completion.Task.WaitAsync(timeout ?? s_timeout);
        return response.ReadBody<TResponse>();
    }

    /// <summary>条件を満たすイベントが届くまで待つ。</summary>
    public async Task<T> WaitForEventAsync<T>(string messageType, Func<T, bool> predicate, TimeSpan timeout)
    {
        var deadline = DateTime.UtcNow + timeout;
        while (DateTime.UtcNow < deadline)
        {
            var found = Events<T>(messageType).Where(predicate).ToList();
            if (found.Count > 0)
            {
                return found[0];
            }
            await Task.Delay(20);
        }
        throw new TimeoutException($"{timeout.TotalSeconds} 秒以内に {messageType} が届かなかった");
    }

    public void Dispose()
    {
        _channel.MessageReceived -= OnMessage;
    }

    private void OnMessage(Envelope envelope)
    {
        if (envelope.Kind == EnvelopeKind.Response && envelope.Corr is { } corr && _pending.TryRemove(corr, out var completion))
        {
            completion.TrySetResult(envelope);
        }
        else if (envelope.Kind == EnvelopeKind.Event)
        {
            _events.Enqueue(envelope);
        }
    }
}
