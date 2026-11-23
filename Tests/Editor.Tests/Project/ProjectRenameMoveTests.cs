using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// FR-PRJ-05（D-EDT-18）: Project の画面の操作。リネームは F2 か右クリック > Rename で名前をその場で編集し（Enter で確定、Esc でやめる）、
// 移動はフォルダへドラッグする。行き先に同じ名前があるときは何もせず、Console に警告を出す。Undo の対象にしない。
public sealed class ProjectRenameMoveTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly ConsoleViewModel _console = new();

    public void Dispose()
    {
        _files.Dispose();
    }

    private ProjectViewModel Open()
    {
        _console.Attach(_files.Logs);
        _files.Database.Refresh();
        return new ProjectViewModel(new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
    }

    private static AssetItemViewModel Item(ProjectViewModel project, string name) => project.Items.Single(item => item.Name == name);

    [Fact]
    public void F2_starts_editing_the_name_and_Enter_renames_the_file_and_its_meta()
    {
        _files.Write("Assets/Brick.png");
        var project = Open();
        var guid = _files.Guid("Assets/Brick.png");

        var item = Item(project, "Brick");
        project.BeginRename(item);
        Assert.True(item.IsRenaming);
        Assert.Equal("Brick", item.EditName);   // 拡張子を除いた、今の名前から始める
        Assert.Same(item, project.RenamingItem);

        item.EditName = "Wall";
        project.CommitRename();

        Assert.False(item.IsRenaming);
        Assert.Null(project.RenamingItem);
        Assert.False(_files.Exists("Assets/Brick.png"));
        Assert.True(_files.Exists("Assets/Wall.png"));
        Assert.True(_files.Exists("Assets/Wall.png.meta"));
        Assert.False(_files.Exists("Assets/Brick.png.meta"));
        Assert.Equal(guid, _files.Guid("Assets/Wall.png"));
        Assert.Equal(["Wall"], project.Items.Select(row => row.Name));   // 一覧も新しい名前
        Assert.Equal(0, _console.WarningCount);
    }

    [Fact]
    public void Escape_cancels_and_the_name_stays()
    {
        _files.Write("Assets/Brick.png");
        var project = Open();

        var item = Item(project, "Brick");
        project.BeginRename(item);
        item.EditName = "Wall";
        project.CancelRename();

        Assert.False(item.IsRenaming);
        Assert.Null(project.RenamingItem);
        Assert.True(_files.Exists("Assets/Brick.png"));
        Assert.False(_files.Exists("Assets/Wall.png"));
        Assert.Equal(["Brick"], project.Items.Select(row => row.Name));
    }

    [Fact]
    public void Committing_the_same_name_does_nothing_and_does_not_warn()
    {
        _files.Write("Assets/Brick.png");
        var project = Open();

        var item = Item(project, "Brick");
        project.BeginRename(item);
        project.CommitRename();

        Assert.True(_files.Exists("Assets/Brick.png"));
        Assert.Equal(0, _console.WarningCount);
    }

    [Fact]
    public void Renaming_to_a_name_that_exists_does_nothing_and_warns_once_in_the_console()
    {
        _files.Write("Assets/Brick.png", "brick");
        _files.Write("Assets/Wall.png", "wall");
        var project = Open();
        var guid = _files.Guid("Assets/Brick.png");

        var item = Item(project, "Brick");
        project.BeginRename(item);
        item.EditName = "Wall";
        project.CommitRename();

        Assert.Equal("brick", _files.Read("Assets/Brick.png"));
        Assert.Equal("wall", _files.Read("Assets/Wall.png"));
        Assert.Equal(guid, _files.Guid("Assets/Brick.png"));
        Assert.Equal(1, _console.WarningCount);
        Assert.Contains("Assets/Wall.png", Assert.Single(_console.VisibleEntries).Message);
        Assert.False(item.IsRenaming);
    }

    [Fact]
    public void A_folder_can_be_renamed_and_stays_selected_under_its_new_name()
    {
        _files.Write("Assets/Models/Sponza/Sponza.gltf");
        var project = Open();
        var guid = _files.Guid("Assets/Models/Sponza/Sponza.gltf");
        project.NavigateCommand.Execute("Assets/Models/Sponza");

        project.NavigateCommand.Execute("Assets/Models");
        var folder = Item(project, "Sponza");
        project.BeginRename(folder);
        folder.EditName = "Atrium";
        project.CommitRename();

        Assert.Equal(guid, _files.Guid("Assets/Models/Atrium/Sponza.gltf"));
        Assert.Equal("Assets/Models", project.SelectedFolder!.RelativePath);
        Assert.Equal(["Atrium"], project.Items.Select(row => row.Name));
    }

    [Fact]
    public void The_root_assets_folder_cannot_be_renamed()
    {
        var project = Open();
        project.NavigateCommand.Execute("Assets");
        var root = project.Folders.Single();
        var asItem = new AssetItemViewModel(root.RelativePath, isFolder: true, _ => { });

        project.BeginRename(asItem);

        Assert.False(asItem.IsRenaming);
        Assert.Null(project.RenamingItem);
    }

    [Fact]
    public void Starting_another_rename_ends_the_one_in_progress()
    {
        _files.Write("Assets/A.png");
        _files.Write("Assets/B.png");
        var project = Open();

        var a = Item(project, "A");
        var b = Item(project, "B");
        project.BeginRename(a);
        project.BeginRename(b);

        Assert.False(a.IsRenaming);
        Assert.True(b.IsRenaming);
    }

    [Fact]
    public void Dropping_on_a_folder_moves_the_files_and_their_metas_and_keeps_the_guids()
    {
        _files.Write("Assets/Brick.png");
        _files.Write("Assets/Sky.volumeprofile");
        _files.MakeFolder("Assets/Other");
        var project = Open();
        var brick = _files.Guid("Assets/Brick.png");
        var sky = _files.Guid("Assets/Sky.volumeprofile");

        project.MoveTo([Item(project, "Brick"), Item(project, "Sky")], "Assets/Other");

        Assert.True(_files.Exists("Assets/Other/Brick.png.meta"));
        Assert.True(_files.Exists("Assets/Other/Sky.volumeprofile.meta"));
        Assert.False(_files.Exists("Assets/Brick.png"));
        Assert.Equal(brick, _files.Guid("Assets/Other/Brick.png"));
        Assert.Equal(sky, _files.Guid("Assets/Other/Sky.volumeprofile"));
        Assert.Equal(["Other"], project.Items.Select(row => row.Name));   // 今のフォルダの一覧から消える
        project.NavigateCommand.Execute("Assets/Other");
        Assert.Equal(["Brick", "Sky"], project.Items.Select(row => row.Name));
        Assert.Equal(0, _console.WarningCount);
    }

    [Fact]
    public void Dropping_where_the_same_name_exists_leaves_the_file_and_warns_once_in_the_console()
    {
        _files.Write("Assets/Brick.png", "from");
        _files.Write("Assets/Other/Brick.png", "target");
        var project = Open();
        var guid = _files.Guid("Assets/Brick.png");

        project.MoveTo([Item(project, "Brick")], "Assets/Other");

        Assert.Equal("from", _files.Read("Assets/Brick.png"));
        Assert.Equal("target", _files.Read("Assets/Other/Brick.png"));
        Assert.True(_files.Exists("Assets/Brick.png.meta"));
        Assert.Equal(guid, _files.Guid("Assets/Brick.png"));
        Assert.Equal(1, _console.WarningCount);
        Assert.Equal(["Brick", "Other"], project.Items.Select(row => row.Name).Order());
    }

    [Fact]
    public void Several_dropped_items_move_except_the_one_that_conflicts()
    {
        _files.Write("Assets/A.png");
        _files.Write("Assets/B.png");
        _files.Write("Assets/Other/B.png");
        var project = Open();

        project.MoveTo([Item(project, "A"), Item(project, "B")], "Assets/Other");

        Assert.True(_files.Exists("Assets/Other/A.png"));
        Assert.True(_files.Exists("Assets/B.png"));
        Assert.Equal(1, _console.WarningCount);
    }

    [Fact]
    public void Dropping_a_folder_into_itself_warns_and_does_nothing()
    {
        _files.Write("Assets/Models/A/A.gltf");
        var project = Open();
        project.NavigateCommand.Execute("Assets/Models");

        project.MoveTo([Item(project, "A")], "Assets/Models/A");

        Assert.True(_files.Exists("Assets/Models/A/A.gltf"));
        Assert.Equal(1, _console.WarningCount);
    }

    [Fact]
    public void Moving_the_folder_that_is_open_selects_it_at_its_new_place()
    {
        _files.Write("Assets/Models/A/A.gltf");
        _files.MakeFolder("Assets/Archive");
        var project = Open();
        project.NavigateCommand.Execute("Assets/Models/A");

        project.MoveTo([new AssetItemViewModel("Assets/Models/A", isFolder: true, _ => { })], "Assets/Archive");

        Assert.Equal("Assets/Archive/A", project.SelectedFolder!.RelativePath);
        Assert.Equal(["A"], project.Items.Select(row => row.Name));
    }

    [Fact]
    public void Without_a_database_rename_and_move_do_nothing()
    {
        var project = new ProjectViewModel();
        var item = new AssetItemViewModel("Assets/A.png", isFolder: false, _ => { });

        project.BeginRename(item);
        project.MoveTo([item], "Assets");

        Assert.False(item.IsRenaming);
    }
}
