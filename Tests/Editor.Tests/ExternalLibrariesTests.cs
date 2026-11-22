using Xunit;
using System.Text;
using VYaml.Serialization;

namespace SDEngine.Editor.Tests;

// 外部ライブラリ（NuGet）が参照でき、動くことの確認。各ライブラリを使う機能のテストが入ったら、この土台のテストは消してよい。
public class ExternalLibrariesTests
{
    [Fact]
    public void VYaml_reads_yaml()
    {
        var yaml = Encoding.UTF8.GetBytes("guid: 0123456789abcdef\n");

        var values = YamlSerializer.Deserialize<Dictionary<string, string>>(yaml);

        Assert.Equal("0123456789abcdef", values["guid"]);
    }

    [Fact]
    public void VYaml_reports_a_broken_file_as_an_exception()
    {
        var yaml = Encoding.UTF8.GetBytes("list: [1, 2\nkey: {\n");

        Assert.ThrowsAny<Exception>(() => YamlSerializer.Deserialize<Dictionary<string, object>>(yaml));
    }
}
