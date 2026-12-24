using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// シーンのスクリプトのコンポーネントは、型を宣言する .h を m_Script（fileID 11500000）で指す。この参照を Missing にしない。
public class ScriptReferenceNameTests
{
    private const long ScriptFileId = 11500000;

    [Fact]
    public void Reference_catalog_names_a_header_referenced_as_a_script()
    {
        using var project = new AssetProject();
        project.Write("Assets/Scripts/TimeOfDay.h", "x");
        project.Database.Refresh();
        var catalog = new AssetReferenceCatalog(project.Database, new PhysicalAssetFileSystem(project.Root));
        var guid = project.Guid("Assets/Scripts/TimeOfDay.h").ToString();

        Assert.Equal("TimeOfDay", catalog.FindName(new JsonObject { ["guid"] = guid, ["fileID"] = ScriptFileId }));
    }

    [Fact]
    public void Reference_catalog_does_not_name_a_non_header_referenced_as_a_script()
    {
        // スクリプトの fileID が指せるのは .h だけ。ほかのアセットを指していたら、壊れた参照として Missing のままにする。
        using var project = new AssetProject();
        project.Write("Assets/Floor.mat", "x");
        project.Database.Refresh();
        var catalog = new AssetReferenceCatalog(project.Database, new PhysicalAssetFileSystem(project.Root));
        var guid = project.Guid("Assets/Floor.mat").ToString();

        Assert.Null(catalog.FindName(new JsonObject { ["guid"] = guid, ["fileID"] = ScriptFileId }));
    }
}
