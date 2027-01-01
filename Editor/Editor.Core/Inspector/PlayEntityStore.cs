using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// 再生中に 1 つだけ選んだエンティティの、ランタイムの値（<c>PlayEntityValues</c>）を、実行中の木に入れる。
/// 実行中の木への利用者の編集は、<c>EditPlayEntity</c> でランタイムへ送る。編集中のシーンと Undo の履歴には入れない。
/// 編集したコンポーネントには、しばらく届いた値を入れない。編集の前の値が遅れて届き、欄が元に戻って見えるため。
/// UI スレッドで使う。
/// </summary>
public sealed class PlayEntityStore : IDisposable
{
    /// <summary>編集のあと、届いた値を入れずに待つ時間。ランタイムが送る間隔（0.1 秒）の 3 回分。</summary>
    public static readonly TimeSpan EditQuietTime = TimeSpan.FromSeconds(0.3);

    private readonly PlayHierarchyStore _hierarchy;
    private readonly SceneDocument _edited;
    private readonly SelectionService _selection;
    private readonly SchemaDocument _schema;
    private readonly IRuntimeChannel _channel;
    private readonly TimeProvider _time;
    private readonly SynchronizationContext? _context;
    // 型名から、最後に編集した時刻。
    private readonly Dictionary<string, long> _editedAt = [];
    // 型名から、開いている HoldValues の数。
    private readonly Dictionary<string, int> _holds = [];
    private readonly ITimer _timer;
    // 最後に届いた値（控え）。
    private PlayEntityValues? _latest;
    private int _holdGeneration;
    private bool _writing;
    private bool _treeReplaced;
    private bool _disposed;

    public PlayEntityStore(
        PlayHierarchyStore hierarchy, SceneDocument edited, SelectionService selection, SchemaDocument schema,
        IRuntimeChannel channel, TimeProvider time, SynchronizationContext? context)
    {
        ArgumentNullException.ThrowIfNull(hierarchy);
        ArgumentNullException.ThrowIfNull(edited);
        ArgumentNullException.ThrowIfNull(selection);
        ArgumentNullException.ThrowIfNull(schema);
        ArgumentNullException.ThrowIfNull(channel);
        ArgumentNullException.ThrowIfNull(time);
        _hierarchy = hierarchy;
        _edited = edited;
        _selection = selection;
        _schema = schema;
        _channel = channel;
        _time = time;
        _context = context;
        _timer = time.CreateTimer(_ => OnQuietTimer(), null, Timeout.InfiniteTimeSpan, Timeout.InfiniteTimeSpan);
        _hierarchy.KeepsComponents = id => id == Target;
        _hierarchy.ShownChanged += OnShownChanged;
        _hierarchy.Applied += OnTreeApplied;
        _hierarchy.Document.Changed += OnRunningChanged;
        _edited.Changed += OnEditedChanged;
        _selection.Changed += OnSelectionChanged;
    }

    /// <summary>値の入っているエンティティ。まだ届いていなければ null。</summary>
    public EntityId? Target { get; private set; }

    /// <summary>実行中だけのエンティティの値を持つ木。</summary>
    public SceneDocument Document => _hierarchy.Document;

    /// <summary><see cref="Target"/> か、コンポーネントの組が変わった。</summary>
    public event Action? TargetChanged;

    /// <summary>値が変わった。</summary>
    public event Action? ValuesChanged;

    /// <summary><see cref="Target"/> のコンポーネント。ほかのエンティティと、持っていない型では null。</summary>
    public ComponentData? FindComponent(EntityId id, string typeName)
    {
        return Target == id ? Document.Find(id)?.FindComponent(typeName) : null;
    }

    public void Attach(RuntimeEventRouter router)
    {
        ArgumentNullException.ThrowIfNull(router);
        router.Register<PlayEntityValues>(Apply);
    }

    public void Apply(PlayEntityValues message)
    {
        ArgumentNullException.ThrowIfNull(message);
        // 止めたあとと、選択を替えたすぐあとに遅れて届く、前のエンティティの値は捨てる。
        if (!_hierarchy.IsShown || !EntityId.TryParse(message.Entity, out var id) || !IsOnlySelected(id))
        {
            return;
        }
        _latest = message;
        Flush();
    }

    /// <summary>閉じるまで、そのコンポーネントに届いた値を Document に入れない。スライダーのドラッグ中に使う。</summary>
    public IDisposable HoldValues(EntityId id, string typeName)
    {
        ArgumentNullException.ThrowIfNull(typeName);
        if (id != Target)
        {
            return new Hold(null);
        }
        _holds[typeName] = _holds.GetValueOrDefault(typeName) + 1;
        var generation = _holdGeneration;
        return new Hold(() =>
        {
            // Target を捨てたときに、全部を閉じている。
            if (generation != _holdGeneration)
            {
                return;
            }
            if (--_holds[typeName] == 0)
            {
                _holds.Remove(typeName);
                Flush();
            }
        });
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        _timer.Dispose();
        _hierarchy.KeepsComponents = null;
        _hierarchy.ShownChanged -= OnShownChanged;
        _hierarchy.Applied -= OnTreeApplied;
        _hierarchy.Document.Changed -= OnRunningChanged;
        _edited.Changed -= OnEditedChanged;
        _selection.Changed -= OnSelectionChanged;
    }

    private bool IsOnlySelected(EntityId id)
    {
        return _selection.Selected.Count == 1 && _selection.Selected[0] == id;
    }

    private void OnShownChanged()
    {
        if (!_hierarchy.IsShown)
        {
            Drop(notify: true);
        }
    }

    private void OnTreeApplied()
    {
        if (Target is { } target && !Document.Contains(target))
        {
            Drop(notify: true);
            return;
        }
        // 木より先に届いた値と、reset で既定値に戻った値を入れる。ランタイムは、変わらない値を送り直さない。
        Flush();
    }

    private void OnSelectionChanged(object? sender, EventArgs e)
    {
        if (_latest is not null && !(EntityId.TryParse(_latest.Entity, out var id) && IsOnlySelected(id)))
        {
            // 知らせない。Inspector が、入力中の名前を確定してから、自分で作り直す。
            Drop(notify: false);
        }
    }

    private void Drop(bool notify)
    {
        _latest = null;
        _holds.Clear();
        ++_holdGeneration;
        _editedAt.Clear();
        _timer.Change(Timeout.InfiniteTimeSpan, Timeout.InfiniteTimeSpan);
        if (Target is null)
        {
            return;
        }
        Target = null;
        if (notify)
        {
            TargetChanged?.Invoke();
        }
    }

    private bool IsWaiting(string typeName)
    {
        return _holds.ContainsKey(typeName)
            || (_editedAt.TryGetValue(typeName, out var at) && _time.GetElapsedTime(at) < EditQuietTime);
    }

    // 控えを、実行中の木に入れる。編集のあとの待ちと、ドラッグのあいだのコンポーネントには入れない。
    private void Flush()
    {
        if (_latest is not { } latest || !EntityId.TryParse(latest.Entity, out var id) || Document.Find(id) is not { } entity)
        {
            return;
        }
        var componentsChanged = false;
        var valuesChanged = false;
        var arrived = latest.Components as JsonObject ?? [];
        _writing = true;
        try
        {
            using (Document.BeginChangeGroup())
            {
                foreach (var typeName in entity.Components.Select(component => component.TypeName).ToList())
                {
                    if (!arrived.ContainsKey(typeName) && !IsWaiting(typeName))
                    {
                        Document.RemoveComponent(id, typeName);
                        componentsChanged = true;
                    }
                }
                foreach (var (typeName, values) in arrived)
                {
                    if (_schema.FindComponent(typeName) is null || IsWaiting(typeName))
                    {
                        continue;
                    }
                    if (entity.FindComponent(typeName) is null)
                    {
                        Document.AddComponent(id, ComponentData.CreateDefault(_schema, typeName));
                        componentsChanged = true;
                    }
                    valuesChanged |= WriteValues(entity, typeName, values);
                }
                // 祖先は、木にある型の値だけを入れる。足し外しは、木の反映に任せる。
                foreach (var ancestor in latest.Ancestors)
                {
                    if (EntityId.TryParse(ancestor.Entity, out var ancestorId) && Document.Find(ancestorId) is { } parent
                        && ancestor.Components is JsonObject parentValues)
                    {
                        foreach (var (typeName, values) in parentValues)
                        {
                            valuesChanged |= WriteValues(parent, typeName, values);
                        }
                    }
                }
            }
        }
        finally
        {
            _writing = false;
        }

        // 木が作り直されたあとは、組が同じでも知らせる。欄が、古い ComponentData を持っているため。
        var targetChanged = Target != id || componentsChanged || _treeReplaced;
        Target = id;
        _treeReplaced = false;
        if (targetChanged)
        {
            TargetChanged?.Invoke();
        }
        if (valuesChanged)
        {
            ValuesChanged?.Invoke();
        }
    }

    private bool WriteValues(EntityData entity, string typeName, JsonNode? values)
    {
        if (entity.FindComponent(typeName) is not { } component || values is not JsonObject arrived)
        {
            return false;
        }
        var fields = new List<(string Path, JsonNode? Value)>();
        foreach (var (name, value) in arrived)
        {
            if (component.Values.TryGetValue(name, out var current) && !JsonNode.DeepEquals(current, value))
            {
                fields.Add((name, value));
            }
        }
        if (fields.Count == 0)
        {
            return false;
        }
        Document.SetFields(entity.Id, typeName, fields);
        return true;
    }

    // 実行中の木の変化のうち、自分と木の反映が書いたもの以外は、利用者の編集。ランタイムへ送る。
    private void OnRunningChanged(object? sender, SceneChangedEventArgs e)
    {
        if (e.Changes.Any(change => change is DocumentReplaced))
        {
            _treeReplaced = true;
        }
        if (_writing || _hierarchy.IsApplying)
        {
            return;
        }
        var edits = e.Changes.Where(change => change is FieldsChanged or ComponentAdded or ComponentRemoved).ToList();
        if (edits.Count == 0)
        {
            return;
        }
        NoteEdits(edits);
        if (_channel.IsConnected && EditCommandBuilder.Build(Document, edits) is { } command)
        {
            IReadOnlyList<BatchItem> commands = command.Type == Batch.MessageType
                ? command.ReadBody<Batch>().Commands
                : [new BatchItem { Type = command.Type, Body = command.Body }];
            _channel.Send(Envelope.Create(EnvelopeKind.Command, EditPlayEntity.MessageType, new EditPlayEntity { Commands = commands }));
        }
        if (edits.Any(change => change is ComponentAdded or ComponentRemoved))
        {
            TargetChanged?.Invoke();
        }
    }

    // 編集中のシーンにもあるエンティティの編集を、実行中の木にも写す。ランタイムへは、編集中のシーンの側が送る。
    private void OnEditedChanged(object? sender, SceneChangedEventArgs e)
    {
        if (Target is not { } target || Document.Find(target) is not { } running)
        {
            return;
        }
        var componentsChanged = false;
        var valuesChanged = false;
        _writing = true;
        try
        {
            using (Document.BeginChangeGroup())
            {
                foreach (var change in e.Changes)
                {
                    switch (change)
                    {
                        case FieldsChanged fields when fields.Id == target && running.FindComponent(fields.TypeName) is not null:
                            if (EditCommandBuilder.Build(_edited, [fields])?.ReadBody<SetFields>().Fields is JsonObject values)
                            {
                                Document.SetFields(target, fields.TypeName, [.. values.Select(pair => (pair.Key, pair.Value))]);
                                valuesChanged = true;
                            }
                            break;
                        case ComponentAdded added when added.Id == target && running.FindComponent(added.TypeName) is null
                            && _edited.Find(target)?.FindComponent(added.TypeName) is { } source:
                            Document.AddComponent(target, source.Clone());
                            componentsChanged = true;
                            break;
                        case ComponentRemoved removed when removed.Id == target && running.FindComponent(removed.TypeName) is not null:
                            Document.RemoveComponent(target, removed.TypeName);
                            componentsChanged = true;
                            break;
                        default:
                            continue;
                    }
                    NoteEdits([change]);
                }
            }
        }
        finally
        {
            _writing = false;
        }
        if (componentsChanged)
        {
            TargetChanged?.Invoke();
        }
        if (valuesChanged)
        {
            ValuesChanged?.Invoke();
        }
    }

    private void NoteEdits(IEnumerable<SceneChange> edits)
    {
        var now = _time.GetTimestamp();
        foreach (var edit in edits)
        {
            var typeName = edit switch
            {
                FieldsChanged fields => fields.TypeName,
                ComponentAdded added => added.TypeName,
                ComponentRemoved removed => removed.TypeName,
                _ => null,
            };
            if (typeName is not null)
            {
                _editedAt[typeName] = now;
            }
        }
        // 続けて編集したら、最後の編集から測る。
        _timer.Change(EditQuietTime, Timeout.InfiniteTimeSpan);
    }

    private void OnQuietTimer()
    {
        if (_context is null)
        {
            OnQuietElapsed();
        }
        else
        {
            _context.Post(_ => OnQuietElapsed(), null);
        }
    }

    // 編集のあとに何も届いていなくても、控えを入れる。システムが同じフレームで値を戻したときと、
    // 編集が捨てられたときは、ランタイムが何も送らないため。
    private void OnQuietElapsed()
    {
        if (_disposed)
        {
            return;
        }
        var remaining = TimeSpan.Zero;
        foreach (var (typeName, at) in _editedAt.ToList())
        {
            var left = EditQuietTime - _time.GetElapsedTime(at);
            if (left <= TimeSpan.Zero)
            {
                _editedAt.Remove(typeName);
            }
            else if (remaining == TimeSpan.Zero || left < remaining)
            {
                remaining = left;
            }
        }
        if (remaining > TimeSpan.Zero)
        {
            // タイマーは、期限より少し早く鳴ることがある。1 回きりなので、かけ直さないと、残った型の控えがいつまでも入らない。
            // ミリ秒に切り上げる。切り捨てると、0 になってまた早く鳴る。
            _timer.Change(TimeSpan.FromMilliseconds(Math.Ceiling(remaining.TotalMilliseconds)), Timeout.InfiniteTimeSpan);
        }
        Flush();
    }

    private sealed class Hold(Action? close) : IDisposable
    {
        private Action? _close = close;

        public void Dispose()
        {
            var close = _close;
            _close = null;
            close?.Invoke();
        }
    }
}
