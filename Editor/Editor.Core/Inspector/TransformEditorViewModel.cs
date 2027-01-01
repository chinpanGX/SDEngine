using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Transform の手書きの Inspector（窓口は <see cref="TransformView"/>）。Position、Rotation、Scale を、
/// 軸ラベル付きの 3 つの数値欄で出す。Rotation はクォータニオンをオイラー角（度、Z → X → Y の順に回す）で出し、
/// 入力をクォータニオンに戻す（保存はクォータニオン）。数値の確定ごとに <see cref="SetFieldsCommand"/> で Undo 1 回。
/// </summary>
/// <remarks>
/// クォータニオンから戻したオイラー角は、入力と違う組（X が 90 を超える入力など）になることがある。
/// Unity と同じく、最後に入力したオイラー角を覚えておき、データのクォータニオンがその角から作った値と同じあいだは、
/// 覚えた角を見せる（覚えるのは表示のためだけで、保存はしない）。
/// </remarks>
[CustomEditor(TypeName)]
public sealed class TransformEditorViewModel : ICustomComponentEditor
{
    public const string TypeName = "Transform";

    private const string PositionField = "localPosition";
    private const string RotationField = "localRotation";
    private const string ScaleField = "localScale";

    // 同じ回転かを見る許容。保存した値と、角から作り直した値は、float の丸めまで同じになる。
    private const float SameRotationTolerance = 1e-5f;

    // これより小さい角（度）は、クォータニオンから戻すときの float の丸め誤差とみなす。
    // 誤差をそのまま出すと「-1.328E-06」となり、欄の幅で「-1.328」と読めてしまう。
    private const float EulerNoiseDegrees = 1e-4f;

    private readonly TransformView _view;
    private readonly ComponentData _data;
    private readonly ComponentEditContext? _context;
    private readonly IReadOnlyList<VectorComponentViewModel> _positionAll;
    private readonly IReadOnlyList<VectorComponentViewModel> _positionZ;
    private Vector3? _typedEuler;

    public TransformEditorViewModel(ComponentData data, ComponentEditContext? context)
    {
        _data = data;
        _view = new TransformView(data);
        _context = context;
        Position = new TransformVectorRowViewModel(
            "Position", PositionField, () => Shown.LocalPosition, (axis, value) => CommitVector(PositionField, Shown.LocalPosition, axis, value),
            () => IsOverridden(PositionPath()), apply => ChangeOverride(PositionPath(), apply));
        _positionAll = Position.Components;
        _positionZ = [Position.Z];
        ShowPositionAxes();
        Rotation = new TransformVectorRowViewModel(
            "Rotation", RotationField, CurrentEuler, CommitEuler, () => IsOverridden(RotationField), apply => ChangeOverride(RotationField, apply));
        Scale = new TransformVectorRowViewModel(
            "Scale", ScaleField, () => Shown.LocalScale, (axis, value) => CommitVector(ScaleField, Shown.LocalScale, axis, value),
            () => IsOverridden(ScaleField), apply => ChangeOverride(ScaleField, apply));
        Rows = [Position, Rotation, Scale];
        if (_context is not null)
        {
            _context.Scene.Changed += OnSceneChanged;
        }
        if (_context?.PlayValues is { } playValues)
        {
            playValues.Changed += OnPlayValuesChanged;
        }
    }

    // 再生中の値が届いていれば、その値を見せる。編集の計算も、見えている値から行う。
    private TransformView Shown => _context?.PlayValues?.FindComponent(_context.Entity, TypeName) is { } running
        ? new TransformView(running)
        : _view;

    public IReadOnlyList<InspectorRowViewModel> Rows { get; }

    public TransformVectorRowViewModel Position { get; }

    /// <summary>オイラー角（度）の欄。</summary>
    public TransformVectorRowViewModel Rotation { get; }

    public TransformVectorRowViewModel Scale { get; }

    public void Dispose()
    {
        if (_context is not null)
        {
            _context.Scene.Changed -= OnSceneChanged;
        }
        if (_context?.PlayValues is { } playValues)
        {
            playValues.Changed -= OnPlayValuesChanged;
        }
    }

    // Rect Transform があるとき、X と Y は Rect Transform の行が出す。Position の行は Z だけにし、上書きも Z だけで見る。
    // World Space の根の Canvas は、Transform の位置がそのまま置き場所になるので、3 つの成分を出す。
    private bool IsPositionZOnly()
    {
        if (_context is not { } context)
        {
            return false;
        }
        // 値が届いているあいだは、実行中の木で決める。スクリプトが Canvas や Rect Transform を変えていることがある。
        var scene = context.PlayValues?.FindScene(context.Entity) ?? context.Scene;
        return scene.Find(context.Entity)?.FindComponent(RectTransformView.TypeName) is not null
            && !UiParentSize.IsWorldSpaceRoot(scene, context.Entity);
    }

    private string PositionPath()
    {
        return IsPositionZOnly() ? PositionField + ".z" : PositionField;
    }

    private void ShowPositionAxes()
    {
        Position.ShowComponents(IsPositionZOnly() ? _positionZ : _positionAll);
    }

    /// <summary>
    /// 見せるオイラー角。覚えた角から作った回転が、データの回転と同じならその角、違えばデータの回転から戻した角。
    /// 戻した角は、丸め誤差の大きさの成分を 0 にする（打った角は、小さくてもそのまま見せる）。
    /// </summary>
    private Vector3 CurrentEuler()
    {
        var stored = Shown.LocalRotation;
        if (_typedEuler is { } typed && IsSameRotation(EulerAngles.ToQuaternion(typed), stored))
        {
            return typed;
        }
        var euler = EulerAngles.FromQuaternion(stored);
        return new Vector3(DropNoise(euler.X), DropNoise(euler.Y), DropNoise(euler.Z));
    }

    private static float DropNoise(float degrees)
    {
        return MathF.Abs(degrees) < EulerNoiseDegrees ? 0f : degrees;
    }

    private void CommitEuler(int axis, float value)
    {
        if (!float.IsFinite(value))
        {
            return;
        }
        var current = CurrentEuler();
        var next = WithAxis(current, axis, value);
        if (next == current)
        {
            return;
        }
        // 覚える角は、データを書く前に替える（書いたあとの通知で、画面が覚えた角を読むため）。
        _typedEuler = next;
        var rotation = EulerAngles.ToQuaternion(next);
        Commit(RotationField, JsonVectors.Write(rotation.X, rotation.Y, rotation.Z, rotation.W));
        Rotation.NotifyChanged();
    }

    private void CommitVector(string field, Vector3 current, int axis, float value)
    {
        if (!float.IsFinite(value))
        {
            return;
        }
        var next = WithAxis(current, axis, value);
        if (next == current)
        {
            return;
        }
        var written = JsonVectors.Write(next.X, next.Y, next.Z);
        if (_context?.ShowsPlayValues(TypeName) == true)
        {
            // 変えた成分だけを書く。まとめて書くと、ほかの成分の実行中の値がデータに入る。
            Commit($"{field}.{axis}", written[axis]!.DeepClone());
            return;
        }
        Commit(field, written);
    }

    private void Commit(string field, JsonNode value)
    {
        if (_context is null)
        {
            _data.Set(field, value);
            NotifyAll();
            return;
        }
        _context.Undo.Execute(SetFieldsCommand.Create(_context.Scene, _context.Entity, TypeName, (field, value)));
    }

    private void ChangeOverride(string field, bool apply)
    {
        _context?.ChangePrefabOverride(TypeName, field, apply);
    }

    // Prefab のインスタンスで、このフィールドの要素のどれかが上書きか。
    private bool IsOverridden(string field)
    {
        return _context is { } context && context.Scene.Find(context.Entity) is { } entity
            && PrefabOverrides.IsOverridden(entity, TypeName, field);
    }

    private static Vector3 WithAxis(Vector3 value, int axis, float component)
    {
        return axis switch
        {
            0 => value with { X = component },
            1 => value with { Y = component },
            _ => value with { Z = component },
        };
    }

    private static bool IsSameRotation(Quaternion a, Quaternion b)
    {
        // q と -q は同じ回転。
        return (MathF.Abs(a.X - b.X) < SameRotationTolerance && MathF.Abs(a.Y - b.Y) < SameRotationTolerance
                && MathF.Abs(a.Z - b.Z) < SameRotationTolerance && MathF.Abs(a.W - b.W) < SameRotationTolerance)
            || (MathF.Abs(a.X + b.X) < SameRotationTolerance && MathF.Abs(a.Y + b.Y) < SameRotationTolerance
                && MathF.Abs(a.Z + b.Z) < SameRotationTolerance && MathF.Abs(a.W + b.W) < SameRotationTolerance);
    }

    private void NotifyAll()
    {
        Position.NotifyChanged();
        Rotation.NotifyChanged();
        Scale.NotifyChanged();
    }

    // どのコンポーネントの値が届いても呼ばれる。全部の欄に知らせると、打ちかけの文字が消える。
    private void OnPlayValuesChanged()
    {
        ShowPositionAxes();
        Position.NotifyIfChanged();
        Rotation.NotifyIfChanged();
        Scale.NotifyIfChanged();
    }

    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        var context = _context!;
        // 出す成分は、Canvas の Render Mode、Canvas の増減、親の付け替えで変わる。同じ組なら何も起きないので、毎回選び直す。
        ShowPositionAxes();
        if (e.Changes.OfType<FieldsChanged>().Any(change => change.Id == context.Entity && change.TypeName == TypeName))
        {
            NotifyAll();
        }
    }
}
