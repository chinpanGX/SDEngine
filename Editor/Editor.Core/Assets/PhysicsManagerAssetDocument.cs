using System.Collections.Immutable;
using System.Numerics;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// 物理の設定（Unity の Physics、Time、Tags and Layers の、使う項目）。不変。
/// 既定の値は、Runtime（C++ の <c>PhysicsManagerSettings</c>）と同じ表を持つ。
/// </summary>
public sealed record PhysicsManagerSettings
{
    public const int LayerCount = 32;

    public const float MinFixedTimestep = 0.001f;

    /// <summary>Unity の Maximum Allowed Timestep と同じ値。</summary>
    public const float MaxFixedTimestep = 0.3333333f;

    public Vector3 Gravity { get; init; } = new(0f, -9.81f, 0f);

    /// <summary>1 刻みの時間（秒）。</summary>
    public float FixedTimestep { get; init; } = 0.02f;

    /// <summary>添字が片方のレイヤー、ビットがもう片方のレイヤー。立っていれば当たる。</summary>
    public ImmutableArray<uint> LayerCollisionMatrix { get; init; } = [.. Enumerable.Repeat(uint.MaxValue, LayerCount)];

    /// <summary>番号ごとの名前。名前の無い番号は空の文字列。</summary>
    public ImmutableArray<string> LayerNames { get; init; } =
        [.. Enumerable.Range(0, LayerCount).Select(index => TagLayerDefaults.NamedLayers.FirstOrDefault(layer => layer.Index == index)?.Name ?? "")];

    public static PhysicsManagerSettings Default { get; } = new();

    /// <summary>両方の向きが立っているときだけ真（Runtime と同じ）。</summary>
    public bool CanLayersCollide(int a, int b)
    {
        return (LayerCollisionMatrix[a] & (1u << b)) != 0 && (LayerCollisionMatrix[b] & (1u << a)) != 0;
    }

    /// <summary>(a, b) と (b, a) を変える。</summary>
    public PhysicsManagerSettings WithLayerCollision(int a, int b, bool collides)
    {
        var matrix = LayerCollisionMatrix.ToBuilder();
        foreach (var (row, column) in new[] { (a, b), (b, a) })
        {
            matrix[row] = collides ? matrix[row] | (1u << column) : matrix[row] & ~(1u << column);
        }
        return this with { LayerCollisionMatrix = matrix.ToImmutable() };
    }

    /// <summary>1 つの番号の名前を変える。組み込みの番号は変えない。</summary>
    public PhysicsManagerSettings WithLayerName(int index, string name)
    {
        return Inspector.LayerNames.IsBuiltin(index) ? this : this with { LayerNames = LayerNames.SetItem(index, name) };
    }

    // ImmutableArray の == は、中身でなく、元の配列が同じかを見る。
    public bool Equals(PhysicsManagerSettings? other)
    {
        return other is not null && Gravity == other.Gravity && FixedTimestep == other.FixedTimestep
            && LayerCollisionMatrix.SequenceEqual(other.LayerCollisionMatrix) && LayerNames.SequenceEqual(other.LayerNames);
    }

    public override int GetHashCode()
    {
        return HashCode.Combine(Gravity, FixedTimestep, LayerCollisionMatrix[0], LayerNames[0]);
    }
}

/// <summary>
/// メモリ上の物理の設定（<c>Assets/Settings/PhysicsManager.asset</c>）。
/// 編集は <see cref="PhysicsManagerAssetCommands"/> の Undo のコマンドで行う。
/// </summary>
public sealed class PhysicsManagerAssetDocument(string? path = null, PhysicsManagerSettings? settings = null)
    : SettingsAssetDocument<PhysicsManagerSettings>(path, settings ?? PhysicsManagerSettings.Default)
{
    public PhysicsManagerSettings Settings => Value;

    private protected override string Label => "物理の設定";

    private protected override string Write()
    {
        return PhysicsManagerAssetSerializer.Write(this);
    }
}
