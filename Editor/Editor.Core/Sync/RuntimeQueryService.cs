using System.Collections.Concurrent;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// 問い合わせ（<c>qry</c>）を <c>corr</c> を付けて送り、同じ <c>corr</c> の応答を待つ（E → R。<c>PickAt</c>、<c>QueryNodeTree</c>）。
/// 応答は <see cref="IRuntimeChannel.MessageReceived"/>（UI スレッド）で受ける。期限を過ぎたら <see cref="TimeoutException"/>、
/// 送れない（つながっていない）ときと、待っている間に切断されたときは <see cref="InvalidOperationException"/>。
/// </summary>
public sealed class RuntimeQueryService : IDisposable
{
    private readonly IRuntimeChannel _channel;
    private readonly ConcurrentDictionary<long, TaskCompletionSource<Envelope>> _pending = new();
    private long _nextCorr;

    public RuntimeQueryService(IRuntimeChannel channel)
    {
        _channel = channel;
        _channel.MessageReceived += OnMessage;
        _channel.Disconnected += OnDisconnected;
    }

    public async Task<TResponse> AskAsync<TRequest, TResponse>(string type, TRequest message, TimeSpan timeout)
        where TRequest : notnull
    {
        var corr = Interlocked.Increment(ref _nextCorr);
        var completion = new TaskCompletionSource<Envelope>(TaskCreationOptions.RunContinuationsAsynchronously);
        _pending[corr] = completion;
        try
        {
            var result = _channel.Send(Envelope.Create(EnvelopeKind.Query, type, message) with { Corr = corr });
            if (result != SendResult.Sent)
            {
                throw new InvalidOperationException($"{type} を送れない: {result}");
            }
            var response = await completion.Task.WaitAsync(timeout).ConfigureAwait(true);
            if (response.Ok == false)
            {
                var reason = response.Error?["message"]?.GetValue<string>() ?? "失敗の応答";
                throw new InvalidOperationException($"{type} が失敗した: {reason}");
            }
            return response.ReadBody<TResponse>();
        }
        finally
        {
            _pending.TryRemove(corr, out _);
        }
    }

    public void Dispose()
    {
        _channel.MessageReceived -= OnMessage;
        _channel.Disconnected -= OnDisconnected;
    }

    private void OnMessage(Envelope envelope)
    {
        if (envelope.Kind == EnvelopeKind.Response && envelope.Corr is { } corr && _pending.TryRemove(corr, out var completion))
        {
            completion.TrySetResult(envelope);
        }
    }

    private void OnDisconnected()
    {
        foreach (var key in _pending.Keys)
        {
            if (_pending.TryRemove(key, out var completion))
            {
                completion.TrySetException(new InvalidOperationException("ランタイムとの接続が切れた"));
            }
        }
    }
}
