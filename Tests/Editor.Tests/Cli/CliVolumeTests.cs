using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// volume のグループ。同じ Profile を 2 つ作り、片方を Editor.Cli、もう片方を VolumeProfileCommands で書いて、バイト列を比べる。
public sealed class CliVolumeTests : IDisposable
{
    private const string ActualPath = "Assets/actual.volumeprofile";
    private const string ExpectedPath = "Assets/expected.volumeprofile";
    private const string Bloom = "Bloom";

    // Editor.Cli と同じ型情報（出力に写した schema.json の元）。
    private static readonly SchemaDocument s_schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));

    private readonly CliTestHost _host = new();

    public CliVolumeTests()
    {
        foreach (var path in new[] { ActualPath, ExpectedPath })
        {
            var document = NewAssetTemplates.VolumeProfile(s_schema, _host.PathOf(path));
            // 既定と違う値を入れておき、list が既定の値を返すだけでないことを確かめる。
            VolumeProfileCommands.AddComponent(document, Bloom).Do();
            VolumeProfileCommands.Set(document, Bloom, "threshold", true, JsonValue.Create(1.25)).Do();
            document.Save();
        }
    }

    public void Dispose()
    {
        _host.Dispose();
    }

    [Fact]
    public void ListReturnsComponents()
    {
        var result = _host.Run("volume", "list", ActualPath);
        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        var document = VolumeProfileSerializer.Load(_host.PathOf(ActualPath), s_schema);
        var components = json["components"]!.AsArray();
        Assert.Equal(document.Components.Select(c => c.TypeName), components.Select(c => c!["type"]!.GetValue<string>()));
        var bloom = components.Single()!;
        Assert.True(bloom["active"]!.GetValue<bool>());
        var fields = bloom["fields"]!.AsArray().ToDictionary(f => f!["name"]!.GetValue<string>());
        Assert.Equal(document.Find(Bloom)!.Parameters.Keys.Order(StringComparer.Ordinal), fields.Keys.Order(StringComparer.Ordinal));
        foreach (var (name, parameter) in document.Find(Bloom)!.Parameters)
        {
            Assert.Equal(parameter.OverrideState, fields[name]!["override"]!.GetValue<bool>());
            Assert.True(JsonNode.DeepEquals(parameter.Value, fields[name]!["value"]), name);
        }
        Assert.True(fields["threshold"]!["override"]!.GetValue<bool>());
        Assert.Equal(1.25, fields["threshold"]!["value"]!.GetValue<double>());
    }

    [Theory]
    [InlineData("add", "ChromaticAberration")]
    [InlineData("remove", Bloom)]
    public void AddRemoveMatchVolumeProfileCommands(string verb, string typeName)
    {
        var result = _host.Run("volume", verb, ActualPath, typeName);
        Assert.True(result.ExitCode == 0, result.Error);
        AssertMatches(document => verb == "add"
            ? VolumeProfileCommands.AddComponent(document, typeName)
            : VolumeProfileCommands.RemoveComponent(document, typeName));
    }

    [Theory]
    [InlineData("set", "Bloom.intensity", "2.5")]
    [InlineData("set", "Bloom.tint", "[1,0.5,0,1]")]
    [InlineData("override", "Bloom.intensity", "true")]
    [InlineData("override", "Bloom.threshold", "false")]
    [InlineData("active", Bloom, "false")]
    public void SetOverrideActiveMatchVolumeProfileCommands(string verb, string target, string value)
    {
        var result = _host.Run("volume", verb, ActualPath, target, value);
        Assert.True(result.ExitCode == 0, result.Error);
        var dot = target.IndexOf('.', StringComparison.Ordinal);
        AssertMatches(document => verb switch
        {
            "set" => VolumeProfileCommands.SetValue(document, target[..dot], target[(dot + 1)..], JsonNode.Parse(value)),
            "override" => VolumeProfileCommands.SetOverride(document, target[..dot], target[(dot + 1)..], value == "true"),
            _ => VolumeProfileCommands.SetActive(document, target, value == "true"),
        });
    }

    [Fact]
    public void SetWithOutLeavesSource()
    {
        var before = CliTestHost.Hash(_host.PathOf(ActualPath));
        var result = _host.Run("volume", "set", ActualPath, "Bloom.intensity", "2.5", "--out", "Assets/out.volumeprofile");
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ActualPath)));

        var document = VolumeProfileSerializer.Load(_host.PathOf(ExpectedPath), s_schema);
        VolumeProfileCommands.SetValue(document, Bloom, "intensity", JsonValue.Create(2.5)).Do();
        document.Save();
        CliTestHost.AssertSameBytes(_host.PathOf(ExpectedPath), _host.PathOf("Assets/out.volumeprofile"));
    }

    [Theory]
    [InlineData("add", "NoSuchOverride")]
    [InlineData("add", Bloom)]
    [InlineData("remove", "ChromaticAberration")]
    [InlineData("set", "NoSuchOverride.intensity", "1")]
    [InlineData("set", "ChromaticAberration.intensity", "1")]
    [InlineData("set", "Bloom.nothing", "1")]
    [InlineData("set", "Bloom.intensity", "\"x\"")]
    [InlineData("set", "Bloom.tint", "0.5")]
    [InlineData("set", "Bloom.intensity", "not json")]
    [InlineData("set", "Bloom", "1")]
    [InlineData("override", "Bloom.nothing", "true")]
    [InlineData("override", "Bloom.intensity", "yes")]
    [InlineData("active", "NoSuchOverride", "true")]
    public void BadComponentFieldValueReturnsOne(string verb, params string[] rest)
    {
        var before = CliTestHost.Hash(_host.PathOf(ActualPath));
        var result = _host.Run(["volume", verb, ActualPath, .. rest]);
        Assert.Equal(1, result.ExitCode);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ActualPath)));
    }

    [Fact]
    public void MissingProfileReturnsOne()
    {
        Assert.Equal(1, _host.Run("volume", "list", "Assets/none.volumeprofile").ExitCode);
    }

    // 期待側の Profile に同じ操作をコマンドで行って保存し、Editor.Cli が書いたものとバイト列で比べる。
    private void AssertMatches(Func<VolumeProfileDocument, IUndoableCommand> command)
    {
        var document = VolumeProfileSerializer.Load(_host.PathOf(ExpectedPath), s_schema);
        command(document).Do();
        document.Save();
        CliTestHost.AssertSameBytes(_host.PathOf(ExpectedPath), _host.PathOf(ActualPath));
    }
}
