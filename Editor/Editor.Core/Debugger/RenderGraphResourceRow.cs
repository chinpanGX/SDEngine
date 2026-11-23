namespace SDEngine.Editor.Core.Debugger;

/// <summary>行列の 1 マス（あるリソースを、あるパスがどう使うか）。</summary>
public sealed record RenderGraphCell(string Pass, RenderGraphAccess Access)
{
    /// <summary>画面に出す文字。なしは空。</summary>
    public string Text => Access switch
    {
        RenderGraphAccess.Read => "R",
        RenderGraphAccess.Write => "W",
        RenderGraphAccess.ReadWrite => "RW",
        _ => "",
    };
}

/// <summary>行列の 1 行（リソース）。<see cref="Cells"/> は、今の列（<c>RenderGraphViewerViewModel.Passes</c>）と同じ並び。</summary>
public sealed class RenderGraphResourceRow
{
    public RenderGraphResourceRow(string name, string firstPass, string lastPass, IReadOnlyList<RenderGraphCell> cells)
    {
        Name = name;
        FirstPass = firstPass;
        LastPass = lastPass;
        Cells = cells;
    }

    public string Name { get; }

    public string FirstPass { get; }

    public string LastPass { get; }

    /// <summary>生存区間の見出し（「最初のパス → 最後のパス」）。使われないリソースは空。</summary>
    public string Lifetime => FirstPass.Length == 0 ? "" : $"{FirstPass} → {LastPass}";

    public IReadOnlyList<RenderGraphCell> Cells { get; }
}
