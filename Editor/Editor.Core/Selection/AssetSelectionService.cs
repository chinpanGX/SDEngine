namespace SDEngine.Editor.Core.Selection;

/// <summary>
/// 選ばれているアセットのパス（FR-INS-08 の最小の形。FR-EDT-10 の選択の共有のうち、アセット 1 つ分）。
/// Project でアセットを選んだとき、起動の引数 <c>--select-asset</c> が入れ、Inspector が読む。
/// エンティティの選択（<see cref="SelectionService"/>）とは別に持ち、片方を選ぶともう片方は空にする（<c>InspectorViewModel</c> が行う）。
/// </summary>
public sealed class AssetSelectionService
{
    /// <summary>プロジェクトの根からの相対パス（<c>/</c> 区切り）。何も選んでいなければ null。</summary>
    public string? Path { get; private set; }

    /// <summary>VRM のマテリアルのサブアセットを選んだときの、そのマテリアルの番号（FR-TOON-07）。それ以外は null。</summary>
    public int? MaterialIndex { get; private set; }

    /// <summary>中身が変わったとき。同じパスの <see cref="Select"/> では出さない。</summary>
    public event EventHandler? Changed;

    public void Select(string path)
    {
        Set(path.Replace('\\', '/'), null);
    }

    public void SelectMaterial(string path, int materialIndex)
    {
        Set(path.Replace('\\', '/'), materialIndex);
    }

    public void Clear()
    {
        Set(null, null);
    }

    private void Set(string? path, int? materialIndex)
    {
        if (path == Path && materialIndex == MaterialIndex)
        {
            return;
        }
        Path = path;
        MaterialIndex = materialIndex;
        Changed?.Invoke(this, EventArgs.Empty);
    }
}
