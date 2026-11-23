using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// <see cref="RuntimeEventRouter"/> の <c>AssetReloaded</c> の受け手（FR-PRJ-03、D-EDT-23）。ランタイムが、ソースのアセット（テクスチャなど）を
/// 読み直して GPU のリソースを差し替え終えたことを受け、受けた時刻を記録する。統合テストが、ファイルの最終更新時刻との差を読む。
/// </summary>
public sealed class AssetReloadedHandler
{
    private readonly TimeProvider _time;
    private readonly List<AssetReload> _reloads = [];

    public AssetReloadedHandler(TimeProvider? time = null)
    {
        _time = time ?? TimeProvider.System;
    }

    /// <summary>受けた順の記録。</summary>
    public IReadOnlyList<AssetReload> Reloads => _reloads;

    /// <summary>受けるたびに呼ぶ。UI スレッドで呼ばれる。</summary>
    public event Action<AssetReload>? Reloaded;

    /// <summary><see cref="AssetReloaded"/> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<AssetReloaded>(Handle);
    }

    public void Handle(AssetReloaded message)
    {
        var reload = new AssetReload(message.Guid, message.Kind, _time.GetUtcNow());
        _reloads.Add(reload);
        Reloaded?.Invoke(reload);
    }
}

/// <summary>ランタイムが読み直したアセット 1 件。</summary>
/// <param name="Guid">アセットの GUID（ハイフンなし、小文字の 16 進数 32 桁）。</param>
/// <param name="Kind">アセットの種類（<c>Texture</c> など）。</param>
/// <param name="ReceivedAt">エディタが受けた時刻（UTC）。</param>
public sealed record AssetReload(string Guid, string Kind, DateTimeOffset ReceivedAt);
