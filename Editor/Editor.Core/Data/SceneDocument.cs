using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Prefab;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// エディタで開いているシーン 1 つ分の、編集用の正のデータ。エディタで 1 つだけのクラスで、
/// シーンの保存と読み込みが、同じクラスに保存先と保存の操作を足す。
/// 変更はこのクラスの API だけで行い、1 回の呼び出しのあとに <see cref="Changed"/> を 1 回出す。
/// </summary>
public sealed class SceneDocument
{
    public const string UntitledName = "Untitled";

    private readonly Dictionary<EntityId, EntityData> _entities = [];
    private readonly List<EntityId> _roots = [];

    private EnvironmentSettings _environment = EnvironmentSettings.Default;
    private string? _filePath;
    private int _groupDepth;
    private int _runtimeOriginDepth;
    private List<SceneChange>? _pending;

    public event EventHandler<SceneChangedEventArgs>? Changed;

    /// <summary>
    /// シーンの名前、保存先、未保存かどうか（<see cref="DisplayName"/>、<see cref="FilePath"/>、<see cref="IsDirty"/>）だけが変わったときに出す。
    /// 中身の変更は <see cref="Changed"/> で通知する（そのときも <see cref="IsDirty"/> は変わるが、こちらは出さない）。Hierarchy の先頭の行が読む。
    /// </summary>
    public event EventHandler? MetadataChanged;

    /// <summary>無ければ null（まだ保存していないシーン）。</summary>
    public string? FilePath
    {
        get => _filePath;
        set
        {
            if (_filePath == value)
            {
                return;
            }
            _filePath = value;
            MetadataChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    /// <summary>保存先を変える（名前を付けて保存、開いた直後）。null は名前の無いシーン。<see cref="IsDirty"/> は変えない（<see cref="MarkSaved"/> で消す）。</summary>
    public void SetFilePath(string? path)
    {
        FilePath = path;
    }

    /// <summary>ファイル名から拡張子を除いたもの。ファイルが無ければ Untitled。</summary>
    public string DisplayName => string.IsNullOrEmpty(FilePath) ? UntitledName : Path.GetFileNameWithoutExtension(FilePath);

    /// <summary>変更の通知のたびに真になり、<see cref="MarkSaved"/> で偽になる。</summary>
    public bool IsDirty { get; private set; }

    /// <summary>環境の設定（RenderSettings）。</summary>
    public EnvironmentSettings Environment => _environment;

    /// <summary>環境の設定を変える。同じ値なら何もしない。範囲外の強さは範囲に収める。</summary>
    public void SetEnvironment(EnvironmentSettings value)
    {
        value = value.Clamped();
        if (value == _environment)
        {
            return;
        }
        var before = _environment;
        _environment = value;
        Raise(new EnvironmentChanged(before, value));
    }

    public IReadOnlyList<EntityId> Roots => _roots;

    /// <summary>
    /// 閉じる（Dispose）まで、変更の通知（<see cref="Changed"/>）を溜めて、閉じるときに 1 回にまとめて出す（変化の並びはそのまま）。
    /// 親子と Transform の変更を、ランタイムへ 1 つの <c>Batch</c>（Undo 1 回の単位）で送るために使う。入れ子にでき、いちばん外が閉じたときに出す。
    /// <see cref="IsDirty"/> は、変更した時点で変わる。変化が無ければ通知は出さない。
    /// </summary>
    public IDisposable BeginChangeGroup()
    {
        _groupDepth++;
        return new ChangeGroup(this);
    }

    /// <summary>
    /// 閉じる（Dispose）まで、変更の通知（<see cref="Changed"/>）の <see cref="SceneChangedEventArgs.FromRuntime"/> を真にする。
    /// ランタイムがすでに同じ値になっている変更（ギズモのドラッグ中）を、ランタイムへ送り返さないために使う。入れ子にできる。
    /// <see cref="BeginChangeGroup"/> の中の変更は、まとめて出すときの通知なので、この印は付かない。
    /// </summary>
    public IDisposable BeginRuntimeOriginChange()
    {
        _runtimeOriginDepth++;
        return new RuntimeOriginScope(this);
    }

    public int EntityCount => _entities.Count;

    public void MarkSaved()
    {
        if (!IsDirty)
        {
            return;
        }
        IsDirty = false;
        MetadataChanged?.Invoke(this, EventArgs.Empty);
    }

    public EntityData? Find(EntityId id)
    {
        return _entities.GetValueOrDefault(id);
    }

    public bool Contains(EntityId id)
    {
        return _entities.ContainsKey(id);
    }

    /// <summary>根から深さ優先（親が先、兄弟は並びの順）。シーンのファイルのエンティティの順と同じ。</summary>
    public IEnumerable<EntityData> Entities()
    {
        var stack = new Stack<EntityId>(Enumerable.Reverse(_roots));
        while (stack.Count > 0)
        {
            var entity = _entities[stack.Pop()];
            yield return entity;
            foreach (var child in Enumerable.Reverse(entity.Children))
            {
                stack.Push(child);
            }
        }
    }

    /// <summary>index が兄弟の数より大きいときは末尾。</summary>
    /// <exception cref="ArgumentException">同じ ID のエンティティがある、同じ型のコンポーネントが 2 つある。</exception>
    /// <exception cref="KeyNotFoundException">親が無い。</exception>
    public EntityData CreateEntity(EntityId id, EntityId? parent, int index, IEnumerable<ComponentData> components)
    {
        if (_entities.ContainsKey(id))
        {
            throw new ArgumentException($"同じ ID のエンティティがある: {id}", nameof(id));
        }
        var parentData = parent is { } parentId ? RequireEntity(parentId) : null;
        var entity = new EntityData(id, parent, components);
        if (entity.Components.GroupBy(component => component.TypeName).Any(group => group.Count() > 1))
        {
            throw new ArgumentException("同じ型のコンポーネントが 2 つある", nameof(components));
        }

        var siblings = parentData?.ChildList ?? _roots;
        var position = Math.Clamp(index, 0, siblings.Count);
        siblings.Insert(position, id);
        _entities[id] = entity;
        Raise(new EntityCreated(id, parent, position));
        return entity;
    }

    /// <summary>子孫も消す。</summary>
    /// <exception cref="KeyNotFoundException">エンティティが無い。</exception>
    public void DestroyEntity(EntityId id)
    {
        var entity = RequireEntity(id);
        var doomed = new List<EntityId>();
        CollectSubtree(entity, doomed);

        (entity.Parent is { } parent ? _entities[parent].ChildList : _roots).Remove(id);
        foreach (var doomedId in doomed)
        {
            _entities.Remove(doomedId);
        }
        Raise([.. doomed.Select(doomedId => (SceneChange)new EntityDestroyed(doomedId))]);
    }

    /// <summary>parent が null なら根にする。index は、移したあとの兄弟の中の位置（数より大きいときは末尾）。</summary>
    /// <exception cref="KeyNotFoundException">エンティティか親が無い。</exception>
    /// <exception cref="InvalidOperationException">親子が輪になる（親が自分か子孫）。</exception>
    public void Reparent(EntityId id, EntityId? parent, int index)
    {
        var entity = RequireEntity(id);
        var parentData = parent is { } parentId ? RequireEntity(parentId) : null;
        for (var ancestor = parent; ancestor is { } current; ancestor = _entities[current].Parent)
        {
            if (current == id)
            {
                throw new InvalidOperationException("親子が輪になる");
            }
        }

        var oldParent = entity.Parent;
        (oldParent is { } old ? _entities[old].ChildList : _roots).Remove(id);
        var siblings = parentData?.ChildList ?? _roots;
        var position = Math.Clamp(index, 0, siblings.Count);
        siblings.Insert(position, id);
        entity.Parent = parent;
        Raise(new EntityReparented(id, oldParent, parent, position));
    }

    /// <summary>index は並びの中の位置（既定は末尾。数より大きいときも末尾）。外したコンポーネントを元の位置に戻す Undo が使う。</summary>
    /// <exception cref="KeyNotFoundException">エンティティが無い。</exception>
    /// <exception cref="ArgumentException">同じ型のコンポーネントをすでに持っている。</exception>
    public void AddComponent(EntityId id, ComponentData data, int index = int.MaxValue)
    {
        var entity = RequireEntity(id);
        if (entity.FindComponent(data.TypeName) is not null)
        {
            throw new ArgumentException($"すでに持っているコンポーネント: {data.TypeName}", nameof(data));
        }
        entity.ComponentList.Insert(Math.Clamp(index, 0, entity.ComponentList.Count), data);
        Raise(new ComponentAdded(id, data.TypeName));
    }

    /// <exception cref="KeyNotFoundException">エンティティか、そのコンポーネントが無い。</exception>
    public void RemoveComponent(EntityId id, string typeName)
    {
        var entity = RequireEntity(id);
        var index = entity.ComponentList.FindIndex(component => component.TypeName == typeName);
        if (index < 0)
        {
            throw new KeyNotFoundException($"持っていないコンポーネント: {typeName}");
        }
        entity.ComponentList.RemoveAt(index);
        Raise(new ComponentRemoved(id, typeName));
    }

    /// <summary>
    /// Path は、フィールド名か、入れ子の値の道（"localPosition.0"、"a.b"。配列は添字）。
    /// 先頭のフィールドと、道の途中の値が無いときは KeyNotFoundException（どのフィールドも変えない）。
    /// </summary>
    /// <exception cref="KeyNotFoundException">エンティティ、コンポーネント、道の途中の値が無い。</exception>
    public void SetFields(EntityId id, string typeName, IReadOnlyList<(string Path, JsonNode? Value)> fields)
    {
        var entity = RequireEntity(id);
        var component = entity.FindComponent(typeName)
            ?? throw new KeyNotFoundException($"持っていないコンポーネント: {typeName}");
        if (fields.Count == 0)
        {
            return;
        }

        // 途中で失敗しても、どのフィールドも変えないよう、複製に書いてから入れ替える。
        var written = new Dictionary<string, JsonNode?>();
        foreach (var (path, value) in fields)
        {
            WriteFieldPath(component, written, path, value?.DeepClone());
        }
        foreach (var (name, value) in written)
        {
            component.Set(name, value);
        }
        Raise(new FieldsChanged(id, typeName, [.. fields.Select(field => field.Path)]));
    }

    /// <summary>Prefab のインスタンスとのつながりを付け替える（null で普通のエンティティにする）。値とコンポーネントは変えない。</summary>
    /// <exception cref="KeyNotFoundException">エンティティが無い。</exception>
    internal void SetPrefabLink(EntityId id, PrefabLink? link)
    {
        var entity = RequireEntity(id);
        if (entity.PrefabLink == link)
        {
            return;
        }
        entity.PrefabLink = link;
        Raise(new PrefabLinkChanged(id));
    }

    /// <summary>
    /// 中身をすべて入れ替える（読み込みと、全体の読み直し）。entities の順が、根と兄弟の並びになる
    /// （SceneYaml.Read が返す順。親は EntityData.Parent で渡す）。
    /// </summary>
    /// <exception cref="ArgumentException">ID の重複、無い親、親子の輪。</exception>
    public void ReplaceAll(IEnumerable<EntityData> entities, EnvironmentSettings? environment = null)
    {
        var list = entities.ToList();
        var byId = new Dictionary<EntityId, EntityData>();
        foreach (var entity in list)
        {
            if (!byId.TryAdd(entity.Id, entity))
            {
                throw new ArgumentException($"同じ ID のエンティティがある: {entity.Id}", nameof(entities));
            }
        }
        foreach (var entity in list)
        {
            if (entity.Parent is { } parent && !byId.ContainsKey(parent))
            {
                throw new ArgumentException($"親が無いエンティティ: {entity.Id}", nameof(entities));
            }
            var steps = 0;
            for (var ancestor = entity.Parent; ancestor is { } current; ancestor = byId[current].Parent)
            {
                if (++steps > list.Count)
                {
                    throw new ArgumentException($"親子が輪になる: {entity.Id}", nameof(entities));
                }
            }
        }

        _entities.Clear();
        _roots.Clear();
        foreach (var entity in list)
        {
            entity.ChildList.Clear();
        }
        foreach (var entity in list)
        {
            _entities[entity.Id] = entity;
            (entity.Parent is { } parent ? byId[parent].ChildList : _roots).Add(entity.Id);
        }
        _environment = (environment ?? EnvironmentSettings.Default).Clamped();
        Raise(new DocumentReplaced());
    }

    private static void WriteFieldPath(
        ComponentData component, Dictionary<string, JsonNode?> written, string path, JsonNode? value)
    {
        var segments = path.Split('.');
        var field = segments[0];
        if (!component.Values.ContainsKey(field))
        {
            throw new KeyNotFoundException($"{component.TypeName} に無いフィールド: {field}");
        }
        if (segments.Length == 1)
        {
            written[field] = value;
            return;
        }

        // 入れ子の値は、複製に書く。同じ呼び出しの中の前の書き込みも見えるように written を先に引く。
        var root = written.TryGetValue(field, out var pending) ? pending : component.Get(field)?.DeepClone();
        var node = root;
        for (var index = 1; index < segments.Length - 1; index++)
        {
            node = Step(node, segments[index], path);
        }
        var last = segments[^1];
        switch (node)
        {
            case JsonObject target:
                target[last] = value;
                break;
            case JsonArray array when int.TryParse(last, out var position) && position >= 0 && position < array.Count:
                array[position] = value;
                break;
            default:
                throw new KeyNotFoundException($"フィールドの道が合わない: {path}");
        }
        written[field] = root;
    }

    private static JsonNode? Step(JsonNode? node, string segment, string path)
    {
        return node switch
        {
            JsonObject target when target.ContainsKey(segment) => target[segment],
            JsonArray array when int.TryParse(segment, out var position) && position >= 0 && position < array.Count => array[position],
            _ => throw new KeyNotFoundException($"フィールドの道が合わない: {path}"),
        };
    }

    private void CollectSubtree(EntityData entity, List<EntityId> output)
    {
        output.Add(entity.Id);
        foreach (var child in entity.Children)
        {
            CollectSubtree(_entities[child], output);
        }
    }

    private EntityData RequireEntity(EntityId id)
    {
        return _entities.GetValueOrDefault(id) ?? throw new KeyNotFoundException($"エンティティが無い: {id}");
    }

    private void Raise(params SceneChange[] changes)
    {
        IsDirty = true;
        if (_groupDepth > 0)
        {
            (_pending ??= []).AddRange(changes);
            return;
        }
        Changed?.Invoke(this, new SceneChangedEventArgs(changes, _runtimeOriginDepth > 0));
    }

    private void EndChangeGroup()
    {
        if (--_groupDepth > 0)
        {
            return;
        }
        var pending = _pending;
        _pending = null;
        if (pending is { Count: > 0 })
        {
            Changed?.Invoke(this, new SceneChangedEventArgs(pending));
        }
    }

    private sealed class RuntimeOriginScope(SceneDocument document) : IDisposable
    {
        private bool _disposed;

        public void Dispose()
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
            document._runtimeOriginDepth--;
        }
    }

    private sealed class ChangeGroup(SceneDocument document) : IDisposable
    {
        private bool _disposed;

        public void Dispose()
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
            document.EndChangeGroup();
        }
    }
}
