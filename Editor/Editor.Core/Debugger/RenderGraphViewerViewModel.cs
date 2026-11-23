using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>パスの行。選んだときの詳細（Selected pass）にも使う。</summary>
public sealed class RenderGraphPassRow
{
    public RenderGraphPassRow(string name, bool isCulled, string kind, string queue, IReadOnlyList<string> reads, IReadOnlyList<string> writes)
    {
        Name = name;
        IsCulled = isCulled;
        Kind = kind;
        Queue = queue;
        Reads = reads;
        Writes = writes;
    }

    public string Name { get; }

    public bool IsCulled { get; }

    /// <summary>種類。実行するパスは Executed、カリングされたパスは Culled。</summary>
    public string Kind { get; }

    public string Queue { get; }

    public IReadOnlyList<string> Reads { get; }

    public IReadOnlyList<string> Writes { get; }

    public string ReadsText => string.Join(", ", Reads);

    public string WritesText => string.Join(", ", Writes);
}

/// <summary>
/// Render Graph Viewer の ViewModel（FR-DBG-04。S-07）。ランタイムが送ったグラフの情報（<see cref="RenderGraphSnapshotModel"/>）から、
/// パスの行（<see cref="Passes"/>。パスごとに 1 行。詳細とパスの時間の表に使う）と、行列の行（<see cref="Resources"/>。行がリソース、列がパス）を作る。
/// 絞り込み（<see cref="PassFilter"/>）と <see cref="ShowCulled"/> は、パスの行の集合を変え、行列の列も同じ集合に合わせる。
/// Paused（<see cref="IsLive"/> が false）の間は、届いた情報を表に当てず、持っておく。Live に戻したときに、最新のものを当てる。
/// </summary>
public sealed partial class RenderGraphViewerViewModel : ObservableObject
{
    private RenderGraphSnapshotModel? _snapshot;
    private RenderGraphSnapshotModel? _pending;

    /// <summary>カリングされたパスを出すか。初めは ON（S-07 の図のとおり）。</summary>
    [ObservableProperty]
    private bool _showCulled = true;

    /// <summary>パス名に、この文字を含むパスだけを残す（大文字と小文字は区別しない）。空なら絞らない。</summary>
    [ObservableProperty]
    private string _passFilter = "";

    [ObservableProperty]
    private RenderGraphPassRow? _selectedPass;

    /// <summary>true なら届いた情報をすぐ当てる（Live）。false は止める（Paused）。変わったら <see cref="LiveChanged"/> を出す。</summary>
    [ObservableProperty]
    private bool _isLive = true;

    /// <summary>パスの行（届いた順）。</summary>
    public ObservableCollection<RenderGraphPassRow> Passes { get; } = [];

    /// <summary>行列の行（リソース）。</summary>
    public ObservableCollection<RenderGraphResourceRow> Resources { get; } = [];

    /// <summary><see cref="IsLive"/> が変わった（引数は新しい値）。ランタイムへの <c>SetRenderGraphLive</c> の送信につなぐ。</summary>
    public event Action<bool>? LiveChanged;

    /// <summary>届いた情報を当てる。Paused の間は、当てずに持っておく。</summary>
    public void Apply(RenderGraphSnapshotModel snapshot)
    {
        if (!IsLive)
        {
            _pending = snapshot;
            return;
        }
        Show(snapshot);
    }

    /// <summary>リソースを、パスがどう使うか（いま当てている情報から。表の絞り込みには関係しない）。</summary>
    public RenderGraphAccess Cell(string resource, string pass)
    {
        return _snapshot?.Accesses.FirstOrDefault(access => access.Resource == resource && access.Pass == pass)?.Kind
            ?? RenderGraphAccess.None;
    }

    partial void OnIsLiveChanged(bool value)
    {
        LiveChanged?.Invoke(value);
        if (value && _pending is { } pending)
        {
            _pending = null;
            Show(pending);
        }
    }

    partial void OnShowCulledChanged(bool value)
    {
        Rebuild();
    }

    partial void OnPassFilterChanged(string value)
    {
        Rebuild();
    }

    private void Show(RenderGraphSnapshotModel snapshot)
    {
        _snapshot = snapshot;
        Rebuild();
    }

    private void Rebuild()
    {
        if (_snapshot is not { } snapshot)
        {
            return;
        }
        var selectedName = SelectedPass?.Name;
        var visible = snapshot.Passes
            .Where(pass => ShowCulled || !pass.IsCulled)
            .Where(pass => PassFilter.Length == 0 || pass.Name.Contains(PassFilter, StringComparison.OrdinalIgnoreCase))
            .ToList();

        Passes.Clear();
        foreach (var pass in visible)
        {
            Passes.Add(new RenderGraphPassRow(
                pass.Name,
                pass.IsCulled,
                pass.IsCulled ? "Culled" : "Executed",
                pass.Queue,
                ResourcesOf(snapshot, pass.Name, reads: true),
                ResourcesOf(snapshot, pass.Name, reads: false)));
        }

        var lookup = new Dictionary<(string Resource, string Pass), RenderGraphAccess>();
        foreach (var access in snapshot.Accesses)
        {
            lookup.TryAdd((access.Resource, access.Pass), access.Kind);
        }
        var visibleNames = visible.Select(pass => pass.Name).ToHashSet();
        // 絞っていないときは、使われていないリソースも含めて、すべての行を出す。
        var isFiltering = !ShowCulled || PassFilter.Length > 0;
        Resources.Clear();
        foreach (var resource in snapshot.Resources)
        {
            var touched = snapshot.Accesses.Any(access => access.Resource == resource.Name && visibleNames.Contains(access.Pass));
            if (isFiltering && !touched)
            {
                continue;
            }
            var cells = visible
                .Select(pass => new RenderGraphCell(
                    pass.Name, lookup.GetValueOrDefault((resource.Name, pass.Name), RenderGraphAccess.None)))
                .ToList();
            Resources.Add(new RenderGraphResourceRow(resource.Name, resource.FirstPass, resource.LastPass, cells));
        }

        SelectedPass = selectedName is null ? null : Passes.FirstOrDefault(pass => pass.Name == selectedName);
    }

    // RW は、読むものにも書くものにも入る。
    private static List<string> ResourcesOf(RenderGraphSnapshotModel snapshot, string pass, bool reads)
    {
        return snapshot.Accesses
            .Where(access => access.Pass == pass)
            .Where(access => access.Kind == RenderGraphAccess.ReadWrite
                || access.Kind == (reads ? RenderGraphAccess.Read : RenderGraphAccess.Write))
            .Select(access => access.Resource)
            .ToList();
    }
}
