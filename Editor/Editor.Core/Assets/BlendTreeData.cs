using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>Blend Tree の種類。番号は Unity と C++ と同じ。Direct は、読めるが使えない。</summary>
public enum BlendTreeType
{
    Simple1D = 0,
    SimpleDirectional2D = 1,
    FreeformDirectional2D = 2,
    FreeformCartesian2D = 3,
    Direct = 4,
}

public sealed record BlendTreeChildData
{
    /// <summary>GUID が空のものは、同じファイルの中の木。null は空。</summary>
    public AnimatorMotionReference? Motion { get; init; }

    public float Threshold { get; init; }

    public GraphPosition Position { get; init; }

    public float Speed { get; init; } = 1;

    /// <summary>読んだ要素の木。並べ替えと Undo のあとも、知らない項目を書き戻すために持つ。</summary>
    internal YamlNode? Source { get; init; }
}

public sealed record BlendTreeData
{
    public required long FileId { get; init; }

    public string Name { get; init; } = string.Empty;

    public BlendTreeType Type { get; init; }

    public string ParameterX { get; init; } = string.Empty;

    public string ParameterY { get; init; } = string.Empty;

    /// <summary>1D のしきい値を、最小から最大まで等しい間隔に割り当てる。</summary>
    public bool AutomaticThresholds { get; init; } = true;

    public float MinThreshold { get; init; }

    public float MaxThreshold { get; init; } = 1;

    public IReadOnlyList<BlendTreeChildData> Children { get; init; } = [];
}
