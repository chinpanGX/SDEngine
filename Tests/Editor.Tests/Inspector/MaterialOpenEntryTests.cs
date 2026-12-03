using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests;

// Material（Lit）の Inspector: Mesh Renderer の Materials 欄から Material の Inspector を開く入口。
public class MaterialOpenEntryTests
{
    [Fact]
    public void Reference_catalog_finds_the_project_path_of_a_guid()
    {
        using var project = new AssetProject();
        project.Write("Assets/Floor.mat", "x");
        project.Database.Refresh();
        var catalog = new AssetReferenceCatalog(project.Database, new PhysicalAssetFileSystem(project.Root));
        var reference = new System.Text.Json.Nodes.JsonObject { ["guid"] = project.Guid("Assets/Floor.mat").ToString(), ["fileID"] = 2100000 };

        Assert.Equal("Assets/Floor.mat", catalog.FindPath(reference));
        Assert.Null(catalog.FindPath(new System.Text.Json.Nodes.JsonObject { ["guid"] = new string('0', 32), ["fileID"] = 0 }));
        Assert.Null(catalog.FindPath(null));
    }

    [Fact]
    public void Reference_catalog_names_a_mat_referenced_by_its_main_object_file_id()
    {
        // .mat の参照は .meta の mainObjectFileID（2100000）で書く。Missing にせず、ファイルの名前を出す。
        using var project = new AssetProject();
        project.Write("Assets/Floor.mat", "x");
        project.Database.Refresh();
        var catalog = new AssetReferenceCatalog(project.Database, new PhysicalAssetFileSystem(project.Root));
        var guid = project.Guid("Assets/Floor.mat").ToString();

        Assert.Equal("Floor", catalog.FindName(new System.Text.Json.Nodes.JsonObject { ["guid"] = guid, ["fileID"] = 2100000L }));
        Assert.Equal("Floor", catalog.FindName(new System.Text.Json.Nodes.JsonObject { ["guid"] = guid, ["fileID"] = 0L }));
        Assert.Null(catalog.FindName(new System.Text.Json.Nodes.JsonObject { ["guid"] = guid, ["fileID"] = 12345L }));
    }

    [Fact]
    public void Materials_element_opens_the_mat_in_the_material_inspector_only_for_a_mat_file()
    {
        using var rig = new ReferenceRig("""
            [{"name":"materials","ftype":"list","default":[],"meta":{},"element":{"name":"","ftype":"ref","default":null,"meta":{},"ref":{"kind":"asset","assetType":"Material"}}}]
            """, new System.Text.Json.Nodes.JsonArray(), "materials");
        using var project = new AssetProject();
        project.Write("Assets/Floor.mat", "x");
        project.Database.Refresh();
        var catalog = new AssetReferenceCatalog(project.Database, new PhysicalAssetFileSystem(project.Root));
        var selection = new AssetSelectionService();
        var reference = new System.Text.Json.Nodes.JsonObject { ["guid"] = project.Guid("Assets/Floor.mat").ToString(), ["fileID"] = 2100000 };
        rig.Data.Set("materials", new System.Text.Json.Nodes.JsonArray(reference, null));
        using var rebuilt = InspectorViewModelBuilder.Build(
            rig.Schema, rig.Data, new ComponentEditContext(rig.Scene, rig.Owner.Id, rig.Undo, null, rig.Schema, null, catalog, selection.Select));

        var elements = rebuilt.Field<AssetReferenceListFieldViewModel>("materials").Elements;

        Assert.True(elements[0].CanOpen);
        Assert.False(elements[1].CanOpen);
        elements[0].Open();
        Assert.Equal("Assets/Floor.mat", selection.Path);
    }
}
