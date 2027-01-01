using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// 再生中にランタイムのシステムが変えた値（<c>PlayValues</c>）。Inspector が表示だけに使い、
/// エディタのデータと Undo の履歴は書き換えない。停止すると全部捨てて、表示はエディタのデータの値に戻る。
/// </summary>
public sealed class PlayValueStore
{
    private readonly Dictionary<(EntityId Entity, string Component, string Field), JsonNode?> _values = [];

    /// <summary>値が入れ替わったとき、または捨てたとき。</summary>
    public event Action? Changed;

    private PlayEntityStore? _entities;

    /// <summary>選んだエンティティの値（<c>PlayEntityValues</c>）も、ここから引けるようにする。</summary>
    public void Connect(PlayEntityStore entities)
    {
        ArgumentNullException.ThrowIfNull(entities);
        _entities = entities;
        entities.ValuesChanged += () => Changed?.Invoke();
    }

    /// <summary>選んだエンティティの、実行中のコンポーネント。値が届いていないエンティティと、持っていない型では null。</summary>
    public ComponentData? FindComponent(EntityId entity, string component)
    {
        return _entities?.FindComponent(entity, component);
    }

    /// <summary>値が届いているエンティティなら、実行中の木。ほかは null。祖先の値を読むのに使う。</summary>
    public SceneDocument? FindScene(EntityId entity)
    {
        return _entities is { } entities && entities.Target == entity ? entities.Document : null;
    }

    public bool TryGet(EntityId entity, string component, string field, out JsonNode? value)
    {
        if (FindComponent(entity, component) is { } running && running.Values.TryGetValue(field, out value))
        {
            return true;
        }
        return _values.TryGetValue((entity, component, field), out value);
    }

    /// <summary>届いた値を足す（同じ場所は上書き）。エンティティ ID が読めない行は無視する。</summary>
    public void Apply(PlayValues message)
    {
        var changed = false;
        foreach (var entry in message.Values)
        {
            if (EntityId.TryParse(entry.Entity, out var id))
            {
                _values[(id, entry.Component, entry.Field)] = entry.Value?.DeepClone();
                changed = true;
            }
        }
        if (changed)
        {
            Changed?.Invoke();
        }
    }

    public void Clear()
    {
        if (_values.Count > 0)
        {
            _values.Clear();
            Changed?.Invoke();
        }
    }

    /// <summary><c>PlayValues</c> を受け、停止したら捨てる。</summary>
    public void Attach(RuntimeEventRouter router, PlaybackViewModel playback)
    {
        router.Register<PlayValues>(Apply);
        playback.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(PlaybackViewModel.State) && playback.State == PlaybackViewModel.Stopped)
            {
                Clear();
            }
        };
    }
}
