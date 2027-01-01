using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// Project の型のフィルタ。選んでいる型は検索の文字だけから決まり、選ぶ操作は t: の語だけを足し引きする。
public sealed class ProjectTypeFilterTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly ProjectViewModel _project;

    public ProjectTypeFilterTests()
    {
        foreach (var path in new[]
        {
            "Assets/Materials/Stone.mat",
            "Assets/Scripts/Hall.cpp",
            "Assets/Scripts/Hall.h",
            "Assets/Textures/Brick.png",
            "Assets/Settings/Default.renderpipeline",
            "Assets/Scenes/Hall.scene",
        })
        {
            _files.Write(path);
        }
        _files.Database.Refresh();
        _project = new ProjectViewModel(
            new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
    }

    public void Dispose() => _files.Dispose();

    private AssetTypeFilterItem Filter(string type) => _project.TypeFilters.Single(item => item.Type == type);

    private IEnumerable<string> Selected() => _project.TypeFilters.Where(item => item.IsSelected).Select(item => item.Type);

    // action のあいだに、IsSelected の変更を伝えた項目の種類。
    private HashSet<string> Notified(Action action)
    {
        var types = new HashSet<string>();
        foreach (var item in _project.TypeFilters)
        {
            item.PropertyChanged += (_, e) =>
            {
                if (e.PropertyName == nameof(AssetTypeFilterItem.IsSelected))
                {
                    types.Add(item.Type);
                }
            };
        }
        action();
        return types;
    }

    [Fact]
    public void ListsEveryKnownTypeInOrder()
    {
        var types = _project.TypeFilters.Select(item => item.Type).ToList();
        Assert.Equal(
            ["Scene", "Prefab", "VolumeProfile", "Material", "RenderPipelineAsset", "Texture2D", "Model", "Mesh", "VRM",
             "AnimationClip", "AudioClip", "Font", "Script", "AssemblyDefinition", "PhysicsMaterial",
             "AnimatorController", "AudioMixer", "AvatarMask"],
            types);
        Assert.Equal(AssetTypeResolver.KnownTypes, types);
        Assert.Empty(Selected());
    }

    [Fact]
    public void TwoTypesAreCombinedWithOr()
    {
        Filter("Material").IsSelected = true;
        Filter("Script").IsSelected = true;

        Assert.Equal("t:Material t:Script", _project.SearchText);
        Assert.Equal(["Hall", "Hall", "Stone"], _project.Items.Select(item => item.Name).Order());
        Assert.All(_project.Items, item => Assert.Contains(item.AssetType, new[] { "Material", "Script" }));
        Assert.Equal(["Material", "Script"], Selected());
    }

    [Theory]
    [InlineData("")]
    [InlineData("hall")]
    [InlineData("hall  box")]
    [InlineData("hall ")]
    [InlineData("t:Banana hall")]
    public void SelectingAndClearingRestoresTheText(string text)
    {
        _project.SearchText = text;
        var names = AssetSearchQuery.Parse(text).NameTerms;

        Filter("Material").IsSelected = true;
        Assert.True(Filter("Material").IsSelected);
        Assert.Equal(names, AssetSearchQuery.Parse(_project.SearchText).NameTerms);

        Filter("Material").IsSelected = false;
        Assert.Equal(text, _project.SearchText);
    }

    [Theory]
    [InlineData("", "Material", "t:Material")]
    [InlineData("hall", "Material", "hall t:Material")]
    [InlineData("hall ", "Material", "hall  t:Material")]
    [InlineData("hall  t:Material", "Material", "hall ")]
    [InlineData("hall  box", "Material", "hall  box t:Material")]
    [InlineData("hall t:Material box", "Material", "hall box")]
    [InlineData("t:Material t:Script", "Material", "t:Script")]
    [InlineData("t:material hall t:Material", "Material", "hall")]
    [InlineData("t:Texture hall", "Texture2D", "hall")]
    [InlineData("t:Banana", "Material", "t:Banana t:Material")]
    public void ToggleFollowsTheTable(string text, string type, string expected)
    {
        Assert.Equal(expected, AssetSearchQuery.Toggle(text, type));
    }

    [Fact]
    public void TypedTypeMarksOnlyThatItem()
    {
        var notified = Notified(() => _project.SearchText = "t:material");

        Assert.Equal(["Material"], Selected());
        Assert.Equal("t:material", _project.SearchText);
        Assert.Contains("Material", notified);
    }

    [Fact]
    public void SettingTheSameValueDoesNothing()
    {
        _project.SearchText = "t:material";
        Filter("Material").IsSelected = true;
        Assert.Equal("t:material", _project.SearchText);
        Filter("Script").IsSelected = false;
        Assert.Equal("t:material", _project.SearchText);
    }

    [Fact]
    public void AliasIsMarkedAndRemoved()
    {
        _project.SearchText = "t:Texture hall";
        Assert.Equal(["Texture2D"], Selected());

        Filter("Texture2D").IsSelected = false;
        Assert.Equal("hall", _project.SearchText);
        Assert.Empty(Selected());
    }

    [Fact]
    public void DeletingTheWordClearsTheMark()
    {
        Filter("Material").IsSelected = true;
        Filter("Script").IsSelected = true;

        Assert.Contains("Material", Notified(() => _project.SearchText = "t:Script"));
        Assert.Equal(["Script"], Selected());

        Assert.Contains("Script", Notified(() => _project.NavigateCommand.Execute("Assets/Textures")));
        Assert.Empty(Selected());
        Assert.Equal("", _project.SearchText);
    }

    [Fact]
    public void RenderPipelineTypeFindsRenderPipelineFiles()
    {
        _project.SearchText = "t:RenderPipelineAsset";
        var item = Assert.Single(_project.Items);
        Assert.Equal("Default", item.Name);
        Assert.Equal("RenderPipelineAsset", item.AssetType);
    }
}
