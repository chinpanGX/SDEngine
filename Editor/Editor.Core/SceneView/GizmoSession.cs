using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// ギズモのドラッグ 1 回分（FR-SV-05。D-EDT-10、Q-EDT-14）。ドラッグ中はランタイムが先にエンティティを動かして見せ、
/// エディタは <c>GizmoBegin</c> で <see cref="UndoTransaction"/> を開き、今開いているセッションの <c>GizmoUpdate</c> だけをデータに反映する
/// （ランタイムはすでに同じ値なので、ランタイムへは送り返さない。<see cref="SceneDocument.BeginRuntimeOriginChange"/>）。
/// <c>GizmoEnd</c> で最後の値を入れて Undo を 1 項目積み、確定の値を <c>SetFields</c>（複数なら <c>Batch</c>）でランタイムへ送る（エコーバック）。
/// 切断したときは、開始の値に戻して Undo を積まない。<c>GizmoCancel</c> も開始の値に戻して Undo を積まず、
/// 開始の値を送ってランタイムの先の動きを戻す。UI スレッドで使う。
/// </summary>
public sealed class GizmoSession : IDisposable
{
    private static readonly string[] s_transformFields = ["localPosition", "localRotation", "localScale"];

    private readonly SceneDocument _document;
    private readonly UndoStack _stack;
    private readonly IRuntimeChannel _channel;
    private readonly Action<bool>? _onDraggingChanged;
    private readonly List<EntityId> _targets = [];
    private readonly Dictionary<EntityId, TransformValues> _expected = [];
    private readonly List<EntityId> _ignoredTargets = [];
    private UndoTransaction? _transaction;
    private int _session;
    private int? _ignoredSession;
    private bool _stale;
    private bool _open;
    private RuntimeConnectionManager? _manager;

    private readonly record struct TransformValues(System.Numerics.Vector3 Position, System.Numerics.Quaternion Rotation, System.Numerics.Vector3 Scale);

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

    /// <summary>接続の管理の <see cref="RuntimeConnectionManager.Disconnected"/>（プロセス終了などで Stopped になったとき）も、切断として受ける（FR-EDT-15）。</summary>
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
            transaction = _stack.BeginTransaction(message.Tool switch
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
            foreach (var state in message.Entities)
            {
                if (EntityId.TryParse(state.Guid, out var ignoredId) && _document.Find(ignoredId)?.FindComponent(TransformView.TypeName) is not null)
                {
                    _ignoredTargets.Add(ignoredId);
                }
            }
            return;
        }
        _transaction = transaction;
        _session = message.Session;
        _targets.Clear();
        _expected.Clear();
        _stale = false;
        foreach (var state in message.Entities)
        {
            if (EntityId.TryParse(state.Guid, out var id) && _document.Find(id)?.FindComponent(TransformView.TypeName) is { } component)
            {
                _targets.Add(id);
                // ランタイムの開始の値がエディタの今の値と違うなら（未確定の入力が、このドラッグの開始のあとに確定したなど）、
                // エディタの値が正なので、このセッションは反映しない（エディタの確定値が正。21 §3.4）。
                var current = new TransformView(component);
                if (ViewCameraState.ReadVector3(state.LocalPosition) is { } p
                    && ViewCameraState.ReadQuaternion(state.LocalRotation) is { } r
                    && ViewCameraState.ReadVector3(state.LocalScale) is { } sc
                    && current.LocalPosition == p && current.LocalRotation == r && current.LocalScale == sc)
                {
                    _expected[id] = new TransformValues(p, r, sc);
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
        Apply(message.Entities);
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
        Apply(message.Entities);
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

    private void Apply(IReadOnlyList<GizmoEntityState> states)
    {
        if (_transaction is null || _stale)
        {
            return;
        }
        // ランタイムはすでにこの値なので、編集の命令として送り返さない。
        using var scope = _document.BeginRuntimeOriginChange();
        foreach (var state in states)
        {
            if (!EntityId.TryParse(state.Guid, out var id) || !_targets.Contains(id)
                || ViewCameraState.ReadVector3(state.LocalPosition) is not { } position
                || ViewCameraState.ReadQuaternion(state.LocalRotation) is not { } rotation
                || ViewCameraState.ReadVector3(state.LocalScale) is not { } scale)
            {
                continue;
            }
            // 値が変わらないなら、コマンドにしない（動かさずに終わったドラッグが、何もしない Undo を積まないため）。
            var current = new TransformView(_document.Find(id)!.FindComponent(TransformView.TypeName)!);
            // 途中でエディタの値が外から変わったら（Inspector の確定など）、エディタの値が正。これ以降は反映しない。
            if (_expected.TryGetValue(id, out var expected)
                && (current.LocalPosition != expected.Position || current.LocalRotation != expected.Rotation || current.LocalScale != expected.Scale))
            {
                _stale = true;
                return;
            }
            if (current.LocalPosition == position && current.LocalRotation == rotation && current.LocalScale == scale)
            {
                continue;
            }
            _transaction.Apply(SetFieldsCommand.Create(
                _document,
                id,
                TransformView.TypeName,
                ("localPosition", Write(position.X, position.Y, position.Z)),
                ("localRotation", Write(rotation.X, rotation.Y, rotation.Z, rotation.W)),
                ("localScale", Write(scale.X, scale.Y, scale.Z))));
            _expected[id] = new TransformValues(position, rotation, scale);
        }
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

    private void SendCurrentValues(IReadOnlyList<EntityId> targets)
    {
        var changes = new List<SceneChange>();
        foreach (var id in targets)
        {
            if (_document.Find(id)?.FindComponent(TransformView.TypeName) is not null)
            {
                changes.Add(new FieldsChanged(id, TransformView.TypeName, s_transformFields));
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
