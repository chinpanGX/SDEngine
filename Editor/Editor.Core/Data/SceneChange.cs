namespace SDEngine.Editor.Core.Data;

/// <summary>
/// SceneDocument の 1 回の変更の API が起こした変化の 1 件。
/// 受け手は、ランタイムへの送信、Hierarchy、選択の整理、Inspector。
/// </summary>
public abstract record SceneChange;

public sealed record EntityCreated(EntityId Id, EntityId? Parent, int Index) : SceneChange;

/// <summary>消えた子孫も 1 件ずつ出す（親より後）。</summary>
public sealed record EntityDestroyed(EntityId Id) : SceneChange;

/// <summary>Index は、新しい親（根なら根の並び）の中の位置。</summary>
public sealed record EntityReparented(EntityId Id, EntityId? OldParent, EntityId? NewParent, int Index) : SceneChange;

public sealed record ComponentAdded(EntityId Id, string TypeName) : SceneChange;

public sealed record ComponentRemoved(EntityId Id, string TypeName) : SceneChange;

public sealed record FieldsChanged(EntityId Id, string TypeName, IReadOnlyList<string> Paths) : SceneChange;

/// <summary>Prefab のインスタンスとのつながりが付いた、外れた（値とコンポーネントは変わらない。ランタイムには送らない）。</summary>
public sealed record PrefabLinkChanged(EntityId Id) : SceneChange;

/// <summary>読み込みや全体の読み直しで、中身がすべて入れ替わった。</summary>
public sealed record DocumentReplaced : SceneChange;

public sealed class SceneChangedEventArgs : EventArgs
{
    public SceneChangedEventArgs(IReadOnlyList<SceneChange> changes, bool fromRuntime = false)
    {
        Changes = changes;
        FromRuntime = fromRuntime;
    }

    public IReadOnlyList<SceneChange> Changes { get; }

    /// <summary>
    /// 変更の元がランタイムの側にあり（ギズモのドラッグ。ランタイムが先に動かして見せている）、ランタイムへ送り返さない変更なら真。
    /// <see cref="SceneDocument.BeginRuntimeOriginChange"/> の中で起きた変更が、これになる。
    /// </summary>
    public bool FromRuntime { get; }
}
