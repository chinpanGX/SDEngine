using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary><see cref="HierarchyViewModel"/> が、シーンの見出しを複数出すときに読む。</summary>
public interface ISceneRowSource
{
    IReadOnlyList<PlaySceneItem> Scenes { get; }

    /// <summary>根のエンティティの、見出しの番号（<see cref="PlaySceneItem.Handle"/>）。</summary>
    int SceneOf(EntityId root);

    /// <summary><see cref="Scenes"/> か、<see cref="SceneOf"/> の答えが変わった。木の変化（Document.Changed）のあとに出す。</summary>
    event Action? ScenesChanged;
}

/// <summary>
/// 再生中にランタイムが送る木（<c>PlayHierarchy</c>）を、表示だけの <see cref="SceneDocument"/> に入れる。
/// 編集中のシーンには入れない（再生中の変化は、ランタイムの中だけのため）。UI スレッドで使う。
/// </summary>
public sealed class PlayHierarchyStore : ISceneRowSource
{
    private readonly SelectionService _selection;
    private readonly SchemaDocument _schema;
    private readonly List<PlayHierarchy> _pending = [];
    private readonly Dictionary<EntityId, int> _sceneOf = [];
    private IReadOnlyList<PlaySceneItem> _scenes = [];
    private PlaybackViewModel? _playback;
    private bool _changingSelection;

    public PlayHierarchyStore(SceneDocument edited, SelectionService selection, SchemaDocument schema)
    {
        ArgumentNullException.ThrowIfNull(edited);
        ArgumentNullException.ThrowIfNull(selection);
        ArgumentNullException.ThrowIfNull(schema);
        _selection = selection;
        _schema = schema;
        _selection.Changed += (_, _) =>
        {
            if (!_changingSelection)
            {
                LostSelection = false;
            }
        };
    }

    /// <summary>実行中の木。表示だけに使い、ランタイムへ送り返さない。</summary>
    public SceneDocument Document { get; } = new();

    /// <summary>再生を始めてから、木を 1 回以上受けたか。停止で偽。</summary>
    public bool IsShown { get; private set; }

    /// <summary>エンティティが消えたために、選択が空になったか。ほかの選択の変化で偽に戻る。</summary>
    public bool LostSelection { get; private set; }

    /// <summary>真のあいだは、エンティティが消えても選択から外さない。</summary>
    public bool KeepsSelection { get; set; }

    public IReadOnlyList<PlaySceneItem> Scenes => _scenes;

    /// <summary><see cref="IsShown"/> が変わった。</summary>
    public event Action? ShownChanged;

    /// <summary>reset の木を、まとめて反映し終えた。</summary>
    public event Action? ResetApplied;

    /// <summary>届いた木を Document に反映しているあいだ、真。Document.Changed を出し終えるまで真のまま。</summary>
    public bool IsApplying { get; private set; }

    /// <summary>1 回の反映と、停止で空にしたあと。<see cref="IsApplying"/> は偽になっている。</summary>
    public event Action? Applied;

    /// <summary>真を返したエンティティのコンポーネントは、足し外ししない。null なら、全部を合わせる。</summary>
    public Func<EntityId, bool>? KeepsComponents { get; set; }

    public event Action? ScenesChanged;

    public int SceneOf(EntityId root)
    {
        return _sceneOf.GetValueOrDefault(root);
    }

    /// <summary><c>PlayHierarchy</c> を受け、停止（切断を含む）で捨てる。</summary>
    public void Attach(RuntimeEventRouter router, PlaybackViewModel playback)
    {
        _playback = playback;
        router.Register<PlayHierarchy>(Apply);
        playback.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(PlaybackViewModel.State) && playback.State == PlaybackViewModel.Stopped)
            {
                Clear();
            }
        };
    }

    public void Apply(PlayHierarchy message)
    {
        ArgumentNullException.ThrowIfNull(message);
        // 止めたあとに届いた分で、実行中の木を出し直さない。
        if (_playback is { State: PlaybackViewModel.Stopped })
        {
            return;
        }
        if (message.Reset)
        {
            _pending.Clear();
        }
        _pending.Add(message);
        if (message.More)
        {
            return;
        }
        // 分けて届いたものを 1 つずつ反映すると、まだ届いていない親を持つ子が出る。まとめて反映する。
        var parts = _pending.ToList();
        _pending.Clear();
        ApplyParts(parts);
    }

    /// <summary>木と見出しを捨てる（停止と切断）。選択は変えない。</summary>
    public void Clear()
    {
        _pending.Clear();
        if (IsShown)
        {
            // 先に知らせる。再生用の行で入力中の名前を、行が消える前に確定できるようにするため。
            IsShown = false;
            ShownChanged?.Invoke();
        }
        if (Document.Roots.Count > 0)
        {
            IsApplying = true;
            try
            {
                Document.ReplaceAll([]);
            }
            finally
            {
                IsApplying = false;
            }
        }
        _sceneOf.Clear();
        if (_scenes.Count > 0)
        {
            _scenes = [];
            ScenesChanged?.Invoke();
        }
        LostSelection = false;
        Applied?.Invoke();
    }

    private void ApplyParts(List<PlayHierarchy> parts)
    {
        var reset = parts.Any(part => part.Reset);
        var removed = parts.SelectMany(part => part.Removed).Select(EntityId.Parse).ToList();
        var entities = parts.SelectMany(part => part.Entities).ToList();
        var selectedBefore = _selection.Selected.Where(Document.Contains).ToHashSet();

        // 見出しは、木より先に新しくする。木の変化の通知で行を作り直す側が、新しい見出しを読むため。
        var scenes = parts[^1].Scenes;
        var scenesChanged = !_scenes.SequenceEqual(scenes);
        _scenes = scenes;
        if (reset)
        {
            _sceneOf.Clear();
        }
        foreach (var item in entities)
        {
            var id = EntityId.Parse(item.Id);
            scenesChanged |= _sceneOf.TryGetValue(id, out var old) && old != item.Scene;
            _sceneOf[id] = item.Scene;
        }

        IsApplying = true;
        try
        {
            using (Document.BeginChangeGroup())
            {
                if (reset)
                {
                    Document.ReplaceAll(entities.Select(item => new EntityData(EntityId.Parse(item.Id), ParentOf(item), ComponentsOf(item))));
                }
                else
                {
                    ApplyChanges(removed, entities);
                }
            }
        }
        finally
        {
            IsApplying = false;
        }
        foreach (var id in _sceneOf.Keys.Where(id => !Document.Contains(id)).ToList())
        {
            _sceneOf.Remove(id);
        }

        if (!KeepsSelection)
        {
            PruneSelection(selectedBefore);
        }
        if (scenesChanged)
        {
            ScenesChanged?.Invoke();
        }
        if (!IsShown)
        {
            IsShown = true;
            ShownChanged?.Invoke();
        }
        if (reset)
        {
            ResetApplied?.Invoke();
        }
        Applied?.Invoke();
    }

    // この順なら、途中で親子が輪にならず、消える親の下から出た子も残る。
    private void ApplyChanges(List<EntityId> removed, List<PlayEntityItem> entities)
    {
        // 名前や型だけが変わったときは、並びに触らない（行の並びの作り直しを避ける）。
        var keepsPlaces = removed.Count == 0 && entities.All(IsInPlace);
        if (!keepsPlaces)
        {
            // 前からあるものは、位置が同じでも根の最後へ移す。残すと、送られていない兄弟より前に残り、並びがずれる。
            foreach (var item in entities)
            {
                var id = EntityId.Parse(item.Id);
                if (Document.Contains(id))
                {
                    Document.Reparent(id, null, int.MaxValue);
                }
            }
        }
        foreach (var id in removed)
        {
            if (Document.Contains(id))
            {
                Document.DestroyEntity(id);
            }
        }
        foreach (var item in entities)
        {
            var id = EntityId.Parse(item.Id);
            if (Document.Find(id) is not { } entity)
            {
                Document.CreateEntity(id, ParentOf(item), item.Index, ComponentsOf(item));
                continue;
            }
            if (!keepsPlaces)
            {
                Document.Reparent(id, ParentOf(item), item.Index);
            }
            Update(entity, item);
        }
    }

    private bool IsInPlace(PlayEntityItem item)
    {
        if (Document.Find(EntityId.Parse(item.Id)) is not { } entity || entity.Parent != ParentOf(item))
        {
            return false;
        }
        var siblings = entity.Parent is { } parent ? Document.Find(parent)!.Children : Document.Roots;
        return item.Index < siblings.Count && siblings[item.Index] == entity.Id;
    }

    private void Update(EntityData entity, PlayEntityItem item)
    {
        if (entity.FindComponent(EntityInfoView.TypeName) is { } info)
        {
            var view = new EntityInfoView(info);
            var fields = new List<(string Path, JsonNode? Value)>();
            if (view.Name != item.Name)
            {
                fields.Add(("name", JsonValue.Create(item.Name)));
            }
            if (view.IsActive != item.IsActive)
            {
                fields.Add(("isActive", JsonValue.Create(item.IsActive)));
            }
            if (fields.Count > 0)
            {
                Document.SetFields(entity.Id, EntityInfoView.TypeName, fields);
            }
        }
        // 値を別に受けているエンティティは、値と一緒に足し外しする。先に足すと、既定値の欄が一瞬出る。
        if (KeepsComponents?.Invoke(entity.Id) == true)
        {
            return;
        }
        foreach (var type in entity.Components.Select(component => component.TypeName).ToList())
        {
            if (type != EntityInfoView.TypeName && !item.Components.Contains(type))
            {
                Document.RemoveComponent(entity.Id, type);
            }
        }
        foreach (var type in item.Components)
        {
            if (entity.FindComponent(type) is null && _schema.FindComponent(type) is not null)
            {
                Document.AddComponent(entity.Id, ComponentData.CreateDefault(_schema, type));
            }
        }
    }

    private static EntityId? ParentOf(PlayEntityItem item)
    {
        return item.Parent.Length == 0 ? null : EntityId.Parse(item.Parent);
    }

    // 値は既定値のまま。アイコンと検索が、型の有無だけを見るため。Prefab のつながりは写さない（再生中の行を青くしない）。
    private List<ComponentData> ComponentsOf(PlayEntityItem item)
    {
        var info = ComponentData.CreateDefault(_schema, EntityInfoView.TypeName);
        _ = new EntityInfoView(info) { Name = item.Name, IsActive = item.IsActive };
        var components = new List<ComponentData> { info };
        foreach (var type in item.Components.Distinct())
        {
            if (type != EntityInfoView.TypeName && _schema.FindComponent(type) is not null)
            {
                components.Add(ComponentData.CreateDefault(_schema, type));
            }
        }
        return components;
    }

    // 反映の前にあって、あとに無くなったものだけを外す。まだ届いていない新しいエンティティ（作った直後の選択）は残す。
    private void PruneSelection(HashSet<EntityId> selectedBefore)
    {
        var remaining = _selection.Selected.Where(id => !selectedBefore.Contains(id) || Document.Contains(id)).ToList();
        if (remaining.Count == _selection.Selected.Count)
        {
            return;
        }
        var primary = _selection.Primary is { } main && remaining.Contains(main)
            ? main
            : (remaining.Count > 0 ? remaining[^1] : (EntityId?)null);
        _changingSelection = true;
        try
        {
            // 先に立てる。選択の変化を聞く側が、この変化の中で読めるようにするため。
            LostSelection = remaining.Count == 0;
            _selection.Set(remaining, primary);
        }
        finally
        {
            _changingSelection = false;
        }
    }
}
