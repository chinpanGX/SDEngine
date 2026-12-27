using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// ギズモのドラッグ 1 回分。ドラッグ中はランタイムが先にエンティティを動かして見せ、
/// エディタは <c>GizmoBegin</c> で <see cref="UndoTransaction"/> を開き、今開いているセッションの <c>GizmoUpdate</c> だけをデータに反映する
/// （ランタイムはすでに同じ値なので、ランタイムへは送り返さない。<see cref="SceneDocument.BeginRuntimeOriginChange"/>）。
/// <c>GizmoEnd</c> で最後の値を入れて Undo を 1 項目積み、確定の値を <c>SetFields</c>（複数なら <c>Batch</c>）でランタイムへ送る（エコーバック）。
/// 切断したときは、開始の値に戻して Undo を積まない。<c>GizmoCancel</c> も開始の値に戻して Undo を積まず、
/// 開始の値を送ってランタイムの先の動きを戻す。UI スレッドで使う。
/// </summary>
public sealed class GizmoSession : IDisposable
{
    // ドラッグで変わるフィールド。Default は、エディタのデータの形が違うときに読む値（型付きの窓口の既定値と同じ）。
    private static readonly FieldDef[] s_transformFields =
    [
        new("localPosition", [0, 0, 0]), new("localRotation", [0, 0, 0, 1]), new("localScale", [1, 1, 1]),
    ];

    // Pivot は、つまみのドラッグでは変わらないので入れない。
    private static readonly FieldDef[] s_rectFields =
    [
        new(RectTransformView.AnchorMinField, [0.5f, 0.5f]), new(RectTransformView.AnchorMaxField, [0.5f, 0.5f]),
        new(RectTransformView.AnchoredPositionField, [0, 0]), new(RectTransformView.SizeDeltaField, [100, 100]),
    ];

    private static readonly float[] s_unreadable = [];

    private readonly SceneDocument _document;
    private readonly UndoStack _stack;
    private readonly IRuntimeChannel _channel;
    private readonly Action<bool>? _onDraggingChanged;
    private readonly List<Target> _targets = [];
    private readonly Dictionary<Target, float[][]> _expected = [];
    private readonly List<Target> _ignoredTargets = [];
    private UndoTransaction? _transaction;
    private int _session;
    private int? _ignoredSession;
    private bool _stale;
    private bool _open;
    private RuntimeConnectionManager? _manager;

    private sealed record FieldDef(string Name, float[] Default);

    /// <summary>ドラッグの対象のコンポーネント 1 つ。Transform と Rect Transform を、同じ処理に通すための形。</summary>
    private readonly record struct Target(EntityId Id, string TypeName)
    {
        public FieldDef[] Fields => TypeName == RectTransformView.TypeName ? s_rectFields : s_transformFields;
    }

    /// <summary>メッセージの 1 件。Values は、<see cref="Target.Fields"/> と同じ並び。</summary>
    private readonly record struct State(string Guid, string TypeName, JsonNode?[] Values);

    /// <param name="document">エディタのデータ。</param>
    /// <param name="stack">Undo の履歴。</param>
    /// <param name="channel">ランタイムへの送信の窓口（同期の通し番号を付ける <see cref="SyncSession"/> を渡す）。切断の通知も、ここから受ける。</param>
    /// <param name="onDraggingChanged">ドラッグの開始（true）と終了（false）。ドラッグ中は digest の確認を止める（<see cref="SyncSession.IsDragging"/>）。</param>
    public GizmoSession(SceneDocument document, UndoStack stack, IRuntimeChannel channel, Action<bool>? onDraggingChanged = null)
    {
        _document = document;
        _stack = stack;
        _channel = channel;
        _onDraggingChanged = onDraggingChanged;
        _channel.Disconnected += OnDisconnected;
    }

    /// <summary>ドラッグのセッションが開いている（<c>GizmoBegin</c> から <c>GizmoEnd</c> / <c>GizmoCancel</c> / 切断まで）。</summary>
    public bool IsOpen => _open;

    /// <summary>4 つのメッセージの受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<GizmoBegin>(OnBegin);
        router.Register<GizmoUpdate>(OnUpdate);
        router.Register<GizmoEnd>(OnEnd);
        router.Register<GizmoCancel>(OnCancel);
    }

    /// <summary>接続の管理の <see cref="RuntimeConnectionManager.Disconnected"/>（プロセス終了などで Stopped になったとき）も、切断として受ける。</summary>
    public void AttachConnection(RuntimeConnectionManager manager)
    {
        _manager = manager;
        manager.Disconnected += OnDisconnected;
    }

    public void Dispose()
    {
        _channel.Disconnected -= OnDisconnected;
        if (_manager is not null)
        {
            _manager.Disconnected -= OnDisconnected;
        }
        if (_open)
        {
            Close(rollBack: true);
        }
    }

    /// <summary>ドラッグの開始。開いているセッションがあれば、それは取りやめにする（送り返さない）。</summary>
    public void OnBegin(GizmoBegin message)
    {
        if (_open)
        {
            Close(rollBack: true);
        }
        _ignoredSession = null;
        _ignoredTargets.Clear();
        UndoTransaction transaction;
        try
        {
            // UI のつまみは、位置と大きさをまとめて変えるので、ツールの名前にしない。
            transaction = _stack.BeginTransaction(message.Entities.Count == 0 && message.Rects.Count > 0
                ? "Rect Transform"
                : message.Tool switch
                {
                    GizmoTool.Rotate => "Rotate",
                    GizmoTool.Scale => "Scale",
                    _ => "Move",
                });
        }
        catch (InvalidOperationException)
        {
            // 別のドラッグ（Inspector のスライダーなど）が履歴を使っている。このセッションの Update と End は無視する。
            // ただしランタイムは先に動かしているので、End と Cancel でエディタの値を送って戻す。
            _ignoredSession = message.Session;
            foreach (var state in States(message.Entities, message.Rects))
            {
                if (EntityId.TryParse(state.Guid, out var ignoredId) && _document.Find(ignoredId)?.FindComponent(state.TypeName) is not null)
                {
                    _ignoredTargets.Add(new Target(ignoredId, state.TypeName));
                }
            }
            return;
        }
        _transaction = transaction;
        _session = message.Session;
        _targets.Clear();
        _expected.Clear();
        _stale = false;
        foreach (var state in States(message.Entities, message.Rects))
        {
            if (EntityId.TryParse(state.Guid, out var id) && _document.Find(id)?.FindComponent(state.TypeName) is { } component)
            {
                var target = new Target(id, state.TypeName);
                _targets.Add(target);
                // ランタイムの開始の値がエディタの今の値と違うなら（未確定の入力が、このドラッグの開始のあとに確定したなど）、
                // エディタの値が正なので、このセッションは反映しない（エディタの確定値が正）。
                if (ReadMessage(target, state) is { } values && Same(ReadDocument(target, component), values))
                {
                    _expected[target] = values;
                }
                else
                {
                    _stale = true;
                }
            }
        }
        _open = true;
        _onDraggingChanged?.Invoke(true);
    }

    /// <summary>ドラッグ中の値。今開いているセッションのものだけを、データに反映する（ランタイムへは送り返さない）。</summary>
    public void OnUpdate(GizmoUpdate message)
    {
        if (!_open || message.Session != _session)
        {
            return;
        }
        Apply(States(message.Entities, message.Rects));
    }

    /// <summary>ドラッグの終了。最後の値を入れて Undo を 1 項目積み、確定の値をランタイムへ送る。</summary>
    public void OnEnd(GizmoEnd message)
    {
        if (TryFinishIgnored(message.Session))
        {
            return;
        }
        if (!_open || message.Session != _session)
        {
            return;
        }
        Apply(States(message.Entities, message.Rects));
        var targets = _targets.ToArray();
        Close(rollBack: false);
        SendCurrentValues(targets);
    }

    /// <summary>取りやめ。開始の値に戻し、Undo を積まず、開始の値をランタイムへ送る（ランタイムの先の動きを戻すため）。</summary>
    public void OnCancel(GizmoCancel message)
    {
        if (TryFinishIgnored(message.Session))
        {
            return;
        }
        if (!_open || message.Session != _session)
        {
            return;
        }
        var targets = _targets.ToArray();
        Close(rollBack: true);
        SendCurrentValues(targets);
    }

    private bool TryFinishIgnored(int session)
    {
        if (_ignoredSession != session)
        {
            return false;
        }
        _ignoredSession = null;
        var targets = _ignoredTargets.ToArray();
        _ignoredTargets.Clear();
        SendCurrentValues(targets);
        return true;
    }

    private void OnDisconnected()
    {
        if (_open)
        {
            // 切断したので、ランタイムへは何も送らない（つなぎ直したときの全体送りで追いつく）。
            Close(rollBack: true);
        }
    }

    private void Apply(IEnumerable<State> states)
    {
        if (_transaction is null || _stale)
        {
            return;
        }
        // ランタイムはすでにこの値なので、編集の命令として送り返さない。
        using var scope = _document.BeginRuntimeOriginChange();
        foreach (var state in states)
        {
            if (!EntityId.TryParse(state.Guid, out var id))
            {
                continue;
            }
            var target = new Target(id, state.TypeName);
            if (!_targets.Contains(target) || ReadMessage(target, state) is not { } values)
            {
                continue;
            }
            // ドラッグの途中で対象が消えたら（エンティティや親の削除）、戻す先が無い。これ以降は反映しない。
            if (_document.Find(id)?.FindComponent(state.TypeName) is not { } component)
            {
                _stale = true;
                return;
            }
            var current = ReadDocument(target, component);
            // 途中でエディタの値が外から変わったら（Inspector の確定など）、エディタの値が正。これ以降は反映しない。
            if (_expected.TryGetValue(target, out var expected) && !Same(current, expected))
            {
                _stale = true;
                return;
            }
            // 値が変わらないなら、コマンドにしない（動かさずに終わったドラッグが、何もしない Undo を積まないため）。
            if (Same(current, values))
            {
                continue;
            }
            var fields = target.Fields;
            var changes = new (string Path, JsonNode? Value)[fields.Length];
            for (var index = 0; index < fields.Length; index++)
            {
                changes[index] = (fields[index].Name, Write(values[index]));
            }
            _transaction.Apply(SetFieldsCommand.Create(_document, id, state.TypeName, changes));
            _expected[target] = values;
        }
    }

    private static IEnumerable<State> States(IReadOnlyList<GizmoEntityState> entities, IReadOnlyList<GizmoRectState> rects)
    {
        foreach (var entity in entities)
        {
            yield return new State(entity.Guid, TransformView.TypeName, [entity.LocalPosition, entity.LocalRotation, entity.LocalScale]);
        }
        foreach (var rect in rects)
        {
            yield return new State(rect.Guid, RectTransformView.TypeName, [rect.AnchorMin, rect.AnchorMax, rect.AnchoredPosition, rect.SizeDelta]);
        }
    }

    /// <summary>メッセージの値。どれかのフィールドの形が違えば null（その 1 件を読み飛ばす）。</summary>
    private static float[][]? ReadMessage(Target target, State state)
    {
        var fields = target.Fields;
        var values = new float[fields.Length][];
        for (var index = 0; index < fields.Length; index++)
        {
            values[index] = JsonVectors.Read(state.Values[index], fields[index].Default.Length, s_unreadable);
            if (ReferenceEquals(values[index], s_unreadable))
            {
                return null;
            }
        }
        return values;
    }

    private static float[][] ReadDocument(Target target, ComponentData component)
    {
        var fields = target.Fields;
        var values = new float[fields.Length][];
        for (var index = 0; index < fields.Length; index++)
        {
            values[index] = JsonVectors.Read(component.Get(fields[index].Name), fields[index].Default.Length, fields[index].Default);
        }
        return values;
    }

    private static bool Same(float[][] left, float[][] right)
    {
        for (var index = 0; index < left.Length; index++)
        {
            if (!left[index].AsSpan().SequenceEqual(right[index]))
            {
                return false;
            }
        }
        return true;
    }

    private void Close(bool rollBack)
    {
        var transaction = _transaction;
        _transaction = null;
        _open = false;
        if (transaction is not null)
        {
            // 開始の値に戻す変更も、ランタイムへは編集の命令として送らない（取りやめは、開始の値を明示して送る）。
            using var scope = _document.BeginRuntimeOriginChange();
            if (rollBack)
            {
                transaction.Cancel();
            }
            else
            {
                transaction.Commit();
            }
        }
        _onDraggingChanged?.Invoke(false);
    }

    private void SendCurrentValues(IReadOnlyList<Target> targets)
    {
        var changes = new List<SceneChange>();
        foreach (var target in targets)
        {
            if (_document.Find(target.Id)?.FindComponent(target.TypeName) is not null)
            {
                changes.Add(new FieldsChanged(target.Id, target.TypeName, [.. target.Fields.Select(field => field.Name)]));
            }
        }
        if (EditCommandBuilder.Build(_document, changes) is { } envelope)
        {
            _channel.Send(envelope);
        }
    }

    private static JsonArray Write(params float[] values)
    {
        var array = new JsonArray();
        foreach (var value in values)
        {
            array.Add(JsonValue.Create((double)value));
        }
        return array;
    }
}
