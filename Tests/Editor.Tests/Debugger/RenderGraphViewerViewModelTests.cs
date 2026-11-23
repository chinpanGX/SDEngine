using SDEngine.Editor.Core.Debugger;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// FR-DBG-04 の受け入れ条件 1、2 と FR-RG-06 の受け入れ条件 2（ViewModel の行数とパス名が Render Graph の出力と一致する）。
// 元のデータは、C++ の RenderGraphSnapshotTests が確かめる共有のファイル（Tests/Data/Debugger/render_graph_snapshot.json。D-TST-09）。
public sealed class RenderGraphViewerViewModelTests
{
    private static RenderGraphViewerViewModel FromSharedSnapshot() =>
        RenderGraphViewerFixture.Create(TestData.Read(RenderGraphViewerFixture.SharedSnapshotPath));

    [Fact]
    public void Rows_and_access_kinds_match_the_render_graph_output()
    {
        var viewer = FromSharedSnapshot();
        var expected = RenderGraphFixture.ExpectedFrom("Debugger/render_graph_snapshot.json");
        Assert.Equal(expected.PassNames, viewer.Passes.Select(pass => pass.Name));
        Assert.Equal(expected.Access("GBufferAlbedo", "Lighting"), viewer.Cell("GBufferAlbedo", "Lighting"));
        Assert.Equal(RenderGraphAccess.Read, viewer.Cell("GBufferAlbedo", "Lighting"));
        Assert.Equal(RenderGraphAccess.Write, viewer.Cell("GBufferAlbedo", "GBuffer"));
        Assert.Equal(RenderGraphAccess.ReadWrite, viewer.Cell("LightingResult", "Output"));
        Assert.Equal(RenderGraphAccess.None, viewer.Cell("GBufferAlbedo", "Output"));
    }

    [Fact]
    public void Rows_MatchPassesOfTheRenderGraphOutput()
    {
        var snapshot = RenderGraphSnapshotModel.Parse(TestData.Read("Debugger/render_graph_snapshot.json"));
        var viewModel = new RenderGraphViewerViewModel();
        viewModel.Apply(snapshot);
        Assert.Equal(snapshot.Passes.Count, viewModel.Passes.Count);
        Assert.Equal(snapshot.Passes.Select(p => p.Name), viewModel.Passes.Select(r => r.Name));
    }

    [Fact]
    public void Resource_rows_have_a_lifetime_and_one_cell_per_visible_pass()
    {
        var viewer = FromSharedSnapshot();
        var albedo = viewer.Resources.Single(resource => resource.Name == "GBufferAlbedo");
        Assert.Equal("GBuffer", albedo.FirstPass);
        Assert.Equal("Lighting", albedo.LastPass);
        Assert.Equal(viewer.Passes.Count, albedo.Cells.Count);
        Assert.Equal(viewer.Passes.Select(pass => pass.Name), albedo.Cells.Select(cell => cell.Pass));
        viewer.ShowCulled = false;
        Assert.Equal(viewer.Passes.Count, viewer.Resources.First().Cells.Count);
    }

    [Fact]
    public void Pass_rows_carry_the_detail_of_the_selected_pass()
    {
        var viewer = FromSharedSnapshot();
        var lighting = viewer.Passes.Single(pass => pass.Name == "Lighting");
        Assert.Equal("Graphics", lighting.Queue);
        Assert.Equal(["GBufferAlbedo"], lighting.Reads);
        Assert.Equal(["LightingResult"], lighting.Writes);
        var output = viewer.Passes.Single(pass => pass.Name == "Output");
        Assert.Equal(["LightingResult"], output.Reads);
        Assert.Equal(["LightingResult", "Output"], output.Writes);
        Assert.False(lighting.IsCulled);
        Assert.NotEqual(lighting.Kind, viewer.Passes.Single(pass => pass.Name == "Unused").Kind);
        viewer.SelectedPass = lighting;
        Assert.Same(lighting, viewer.SelectedPass);
    }

    [Fact]
    public void Paused_viewer_ignores_new_snapshots_until_live_again()
    {
        var viewer = FromSharedSnapshot();
        var before = viewer.Passes.Select(pass => pass.Name).ToList();
        viewer.IsLive = false;
        viewer.Apply(RenderGraphFixture.SnapshotWithExtraPass("Post"));
        Assert.Equal(before, viewer.Passes.Select(pass => pass.Name));
        viewer.IsLive = true;
        Assert.Contains("Post", viewer.Passes.Select(pass => pass.Name));
    }

    [Fact]
    public void Live_changed_is_raised_only_when_the_value_changes()
    {
        var viewer = FromSharedSnapshot();
        var changes = new List<bool>();
        viewer.LiveChanged += changes.Add;
        viewer.IsLive = true;
        viewer.IsLive = false;
        viewer.IsLive = false;
        viewer.IsLive = true;
        Assert.Equal([false, true], changes);
    }

    [Fact]
    public void Show_culled_is_on_at_first_and_toggles_the_culled_pass_rows()
    {
        var viewer = FromSharedSnapshot();
        Assert.True(viewer.ShowCulled);
        Assert.Contains(viewer.Passes, pass => pass.IsCulled);
        viewer.ShowCulled = false;
        Assert.DoesNotContain(viewer.Passes, pass => pass.IsCulled);
        // 列が減ると、そのパスだけが使うリソースの行も無くなる。
        Assert.DoesNotContain(viewer.Resources, resource => resource.Name == "UnusedResult");
        viewer.ShowCulled = true;
        Assert.Contains(viewer.Resources, resource => resource.Name == "UnusedResult");
    }

    [Fact]
    public void Pass_filter_keeps_passes_whose_name_contains_the_text_ignoring_case()
    {
        var viewer = FromSharedSnapshot();
        viewer.PassFilter = "LIGHT";
        Assert.All(viewer.Passes, pass => Assert.Contains("light", pass.Name, StringComparison.OrdinalIgnoreCase));
        Assert.NotEmpty(viewer.Passes);
        Assert.Single(viewer.Passes);
        viewer.PassFilter = "";
        Assert.Equal(4, viewer.Passes.Count);
    }

    [Fact]
    public void The_selected_pass_is_kept_when_it_stays_in_a_new_snapshot_and_cleared_when_it_goes()
    {
        var viewer = FromSharedSnapshot();
        viewer.SelectedPass = viewer.Passes.Single(pass => pass.Name == "Lighting");
        viewer.Apply(RenderGraphFixture.SnapshotWithExtraPass("Post"));
        Assert.Equal("Lighting", viewer.SelectedPass?.Name);
        viewer.PassFilter = "Output";
        Assert.Null(viewer.SelectedPass);
    }

    [Fact]
    public void A_malformed_snapshot_is_rejected()
    {
        Assert.Throws<InvalidDataException>(() => RenderGraphSnapshotModel.Parse("{\"passes\": 3}"));
        Assert.Throws<InvalidDataException>(() => RenderGraphSnapshotModel.Parse("[]"));
    }
}
