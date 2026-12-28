using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Commands;

/// <summary>Material の 1 つのプロパティを、新しい値にする指定。</summary>
public abstract record MaterialPropertyChange(string Property)
{
    internal abstract void Apply(MaterialDocument document);
}

public sealed record FloatChange(string Property, float Value) : MaterialPropertyChange(Property)
{
    internal override void Apply(MaterialDocument document) => document.SetFloat(Property, Value);
}

public sealed record ColorChange(string Property, MaterialColor Value) : MaterialPropertyChange(Property)
{
    internal override void Apply(MaterialDocument document) => document.SetColor(Property, Value);
}

public sealed record TextureChange(string Property, MaterialTexture Value) : MaterialPropertyChange(Property)
{
    internal override void Apply(MaterialDocument document) => document.SetTexture(Property, Value);
}

/// <summary>
/// シェーダを切り替える指定。<see cref="Textures"/>、<see cref="FloatDefaults"/>、<see cref="ColorDefaults"/> は、Material に無いときだけ足す。
/// <see cref="Floats"/> は、いつも書く。
/// </summary>
public sealed record ShaderChange(
    string Guid,
    long FileId,
    int Type,
    IReadOnlyList<string> Textures,
    IReadOnlyDictionary<string, float> FloatDefaults,
    IReadOnlyDictionary<string, MaterialColor> ColorDefaults,
    IReadOnlyDictionary<string, float> Floats) : MaterialPropertyChange("m_Shader")
{
    internal override void Apply(MaterialDocument document) => document.SetShader(this);
}

/// <summary>
/// 1 つの Material の 1 つ以上のプロパティを、前の値から新しい値へ変える。
/// 前の値は、<see cref="Do"/> の直前の Material の内容を複製して控える（Undo はその内容に戻す）。
/// スライダーのドラッグは <see cref="UndoTransaction"/> で 1 回にまとめる（同じプロパティの続けての変更は 1 つに取り込む）。
/// </summary>
[EditorCommand("SetMaterialProperty")]
public sealed class SetMaterialPropertyCommand : IMergeableCommand
{
    private readonly MaterialDocument _document;
    private IReadOnlyList<MaterialPropertyChange> _changes;
    private YamlNode? _before;

    public SetMaterialPropertyCommand(MaterialDocument document, IReadOnlyList<MaterialPropertyChange> changes, string? name = null)
    {
        ArgumentNullException.ThrowIfNull(document);
        if (changes.Count == 0)
        {
            throw new ArgumentException("変更が空", nameof(changes));
        }
        _document = document;
        _changes = changes;
        Name = name ?? $"Set {string.Join(", ", changes.Select(change => change.Property))}";
    }

    public SetMaterialPropertyCommand(MaterialDocument document, MaterialPropertyChange change)
        : this(document, [change])
    {
    }

    public string Name { get; }

    public void Do()
    {
        _before ??= _document.Snapshot();
        foreach (var change in _changes)
        {
            change.Apply(_document);
        }
    }

    public void Undo()
    {
        _document.Restore(_before ?? throw new InvalidOperationException("Do の前に Undo はできない"));
    }

    /// <summary>同じ Material の、同じプロパティの続けての変更（ドラッグ）なら、新しい値だけを取り込む。</summary>
    bool IMergeableCommand.TryMerge(IUndoableCommand next)
    {
        if (next is not SetMaterialPropertyCommand other || !ReferenceEquals(_document, other._document)
            || !_changes.Select(change => change.Property).SequenceEqual(other._changes.Select(change => change.Property)))
        {
            return false;
        }
        _changes = other._changes;
        return true;
    }
}
