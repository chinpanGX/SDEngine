using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Volume Profile の保存と読み込み: 編集 → 保存 → 読み込みの往復で差分がない（完全一致）
public sealed class VolumeProfileSerializerTests : IDisposable
{
    private readonly SchemaDocument _schema = VolumeSamples.LoadSchema();
    private readonly VolumeTempFolder _folder = new();

    public void Dispose()
    {
        _folder.Dispose();
    }

    // 全パラメータ型（9 型）を編集した Profile を、Undo のコマンドで作る。
    private VolumeProfileDocument EditedProfile(string path)
    {
        var document = new VolumeProfileDocument(_schema, path);
        var undo = new UndoStack();
        undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.Second));
        const string all = VolumeSamples.All;
        undo.Execute(VolumeProfileCommands.Set(document, all, "floatValue", true, JsonValue.Create(2.5)));
        undo.Execute(VolumeProfileCommands.Set(document, all, "clampedValue", true, JsonValue.Create(1.25)));
        undo.Execute(VolumeProfileCommands.Set(document, all, "floorValue", false, JsonValue.Create(7.125)));
        undo.Execute(VolumeProfileCommands.Set(document, all, "tint", true, new JsonArray(0.1, 1.5, 3, 0.25)));
        undo.Execute(VolumeProfileCommands.Set(document, all, "flag", true, JsonValue.Create(true)));
        undo.Execute(VolumeProfileCommands.Set(document, all, "quality", true, JsonValue.Create("Ultra")));
        undo.Execute(VolumeProfileCommands.Set(document, all, "mask", true, JsonValue.Create("Assets/Textures/Mask.png")));
        undo.Execute(VolumeProfileCommands.Set(document, all, "response", true, VolumeSamples.Curve((0, 0, 0, 1), (0.5, 0.25, 1.5, -2), (1, 1, 0, 0))));
        undo.Execute(VolumeProfileCommands.Set(document, all, "center", true, new JsonArray(0.1, -0.3)));
        undo.Execute(VolumeProfileCommands.SetActive(document, VolumeSamples.Second, false));
        undo.Execute(VolumeProfileCommands.Set(document, VolumeSamples.Second, "strength", true, JsonValue.Create(0.7)));
        return document;
    }

    [Fact]
    public void EditSaveLoadRoundTripHasNoDifference()
    {
        var path = _folder.File("edited.volumeprofile");
        var original = EditedProfile(path);
        original.Save();
        var bytes = File.ReadAllBytes(path);

        var loaded = VolumeProfileSerializer.Load(path, _schema);

        // メモリ上の Profile と、読み込み直した Profile が同じ
        Assert.Null(VolumeSamples.Difference(original, loaded));
        // 書き直したバイト列も、元のファイルと完全に同じ
        Assert.Equal(bytes, Encoding.UTF8.GetBytes(VolumeProfileSerializer.Write(loaded)));
        // LF だけで、BOM が無い
        Assert.DoesNotContain((byte)'\r', bytes);
        Assert.False(bytes.Length >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF);
        Assert.False(loaded.IsDirty);
    }

    [Fact]
    public void AllNineParameterTypesAreCoveredByTheEditedProfile()
    {
        var fields = _schema.FindVolumeOverride(VolumeSamples.All)!.Fields;
        var kinds = fields.Select(field => field.FieldType switch
        {
            "float" when field.Meta.Range is not null => "ClampedFloat",
            "float" when field.Meta.Min is not null => "MinFloat",
            "float" => "Float",
            "color" => "Color",
            "bool" => "Bool",
            "enum" => "Enum",
            "ref" => "Texture",
            "curve" => "Curve",
            "vec2" => "Vector2",
            var other => other,
        }).Order().ToArray();
        Assert.Equal(["Bool", "ClampedFloat", "Color", "Curve", "Enum", "Float", "MinFloat", "Texture", "Vector2"], kinds);

        var original = EditedProfile(_folder.File("nine.volumeprofile"));
        var component = original.Find(VolumeSamples.All)!;
        // 9 つとも、編集した値が入っている（既定値のままではない）
        Assert.Equal(fields.Select(field => field.Name).Order(), component.Parameters.Keys.Order());
        foreach (var field in fields)
        {
            var parameter = component.Parameters[field.Name];
            var defaultValue = field.DefaultValue!["value"];
            Assert.False(VolumeSamples.SameJson(defaultValue, parameter.Value), field.Name);
        }
    }

    [Fact]
    public void SampleFileReadsAndWritesToTheSameBytes()
    {
        var text = VolumeSamples.SampleText;
        var document = VolumeProfileSerializer.Read(text, _schema);

        Assert.Equal(text, VolumeProfileSerializer.Write(document));
        Assert.DoesNotContain('\r', text);
    }

    // Texture の GUID の参照（今の形）の見本。C++ の VolumeProfileLoaderTests も同じファイルを読む。
    [Fact]
    public void TextureGuidSampleIsReadAndWrittenBackByteForByte()
    {
        var text = VolumeSamples.ReadData("sample_texture_guid.volumeprofile");

        var document = VolumeProfileSerializer.Read(text, _schema);

        var mask = document.Find(VolumeSamples.All)!.Parameters["mask"];
        Assert.True(mask.OverrideState);
        Assert.Equal("0123456789abcdef0123456789abcdef", mask.Value!["guid"]!.GetValue<string>());
        Assert.Equal(0, mask.Value!["fileID"]!.GetValue<long>());
        Assert.Equal(text, VolumeProfileSerializer.Write(document));
    }

    [Fact]
    public void SampleFileValuesAreRead()
    {
        var document = VolumeProfileSerializer.Read(VolumeSamples.SampleText, _schema);

        Assert.Equal([VolumeSamples.All, VolumeSamples.Second, VolumeSamples.Unknown], document.Components.Select(component => component.TypeName));
        var all = document.Find(VolumeSamples.All)!;
        Assert.True(all.IsKnown);
        Assert.True(all.Active);
        Assert.True(all.Parameters["floatValue"].OverrideState);
        Assert.Equal(2.5, all.Parameters["floatValue"].Value!.GetValue<double>());
        Assert.False(all.Parameters["clampedValue"].OverrideState);
        Assert.Equal(4.0, all.Parameters["floorValue"].Value!.GetValue<double>());
        Assert.True(VolumeSamples.SameJson(new JsonArray(0.5, 1.5, 2, 0.25), all.Parameters["tint"].Value));
        Assert.True(all.Parameters["flag"].Value!.GetValue<bool>());
        Assert.Equal("Ultra", all.Parameters["quality"].Value!.GetValue<string>());
        Assert.Equal("Assets/Textures/Mask.png", all.Parameters["mask"].Value!.GetValue<string>());
        Assert.True(VolumeSamples.SameJson(VolumeSamples.Curve((0, 0, 0, 1), (1, 1, 1, 0)), all.Parameters["response"].Value));
        Assert.False(all.Parameters["center"].OverrideState);
        Assert.True(VolumeSamples.SameJson(new JsonArray(0.25, 0.75), all.Parameters["center"].Value));

        var second = document.Find(VolumeSamples.Second)!;
        Assert.False(second.Active);
        Assert.Equal(0.75, second.Parameters["strength"].Value!.GetValue<double>());
        Assert.Empty(document.Validate());
    }

    [Fact]
    public void UnknownComponentAndUnknownParameterAreKeptAndWrittenBack()
    {
        var text = VolumeSamples.SampleText;
        var document = VolumeProfileSerializer.Read(text, _schema);

        var unknown = document.Find(VolumeSamples.Unknown)!;
        Assert.False(unknown.IsKnown);
        Assert.Empty(unknown.Parameters);
        // 型情報にある型の、知らないパラメータは、パラメータの表には入れず、書き戻すために持つ
        Assert.DoesNotContain("legacy", document.Find(VolumeSamples.Second)!.Parameters.Keys, StringComparer.OrdinalIgnoreCase);

        // 知っているところを編集して書いても、知らない型と知らないパラメータが残る
        new UndoStack().Execute(VolumeProfileCommands.Set(document, VolumeSamples.Second, "strength", true, JsonValue.Create(0.125)));
        var written = VolumeProfileSerializer.Write(document);
        Assert.Contains("  m_Legacy: {m_OverrideState: 1, m_Value: 3}\n", written);
        Assert.Contains("  m_TypeName: \"UnknownEffect\"\n  m_Active: 1\n  m_Amount: {m_OverrideState: 1, m_Value: 0.5}\n  m_Names:\n  - alpha\n  - beta\n  m_Pair: {a: 1, b: 2}\n", written);
        Assert.Contains("    m_Value: 0.125\n", written);

        // 書いたものをもう一度読んで書いても同じ
        Assert.Equal(written, VolumeProfileSerializer.Write(VolumeProfileSerializer.Read(written, _schema)));
    }

    [Fact]
    public void RemovingAndUndoingKeepsUnknownContentAtTheSamePosition()
    {
        var text = VolumeSamples.SampleText;
        var document = VolumeProfileSerializer.Read(text, _schema);
        var undo = new UndoStack();

        undo.Execute(VolumeProfileCommands.RemoveComponent(document, VolumeSamples.Unknown));
        undo.Execute(VolumeProfileCommands.RemoveComponent(document, VolumeSamples.Second));
        Assert.Equal([VolumeSamples.All], document.Components.Select(component => component.TypeName));
        Assert.DoesNotContain("m_Legacy", VolumeProfileSerializer.Write(document));

        undo.Undo();
        undo.Undo();

        Assert.Equal(text, VolumeProfileSerializer.Write(document));
    }

    [Fact]
    public void ComponentOrderFollowsTheComponentsListOfTheProfile()
    {
        var document = new VolumeProfileDocument(_schema);
        var undo = new UndoStack();
        undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.Second));
        undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));

        var loaded = VolumeProfileSerializer.Read(VolumeProfileSerializer.Write(document), _schema);

        Assert.Equal([VolumeSamples.Second, VolumeSamples.All], loaded.Components.Select(component => component.TypeName));
    }

    [Fact]
    public void FileIdsAreTheHash64OfTheTypeNameAndTheProfileIsEleven4Hundred000()
    {
        var document = new VolumeProfileDocument(_schema);
        new UndoStack().Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));

        var text = VolumeProfileSerializer.Write(document);

        var fileId = unchecked((long)Hash64.Compute(VolumeSamples.All));
        Assert.StartsWith("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!114 &11400000\nMonoBehaviour:\n  serializedVersion: 1\n  m_TypeName: \"VolumeProfile\"\n", text);
        Assert.Contains($"  - {{fileID: {fileId}}}\n", text);
        Assert.Contains($"--- !u!114 &{fileId}\nMonoBehaviour:\n", text);
    }

    [Fact]
    public void EmptyProfileRoundTrips()
    {
        var document = new VolumeProfileDocument(_schema);

        var text = VolumeProfileSerializer.Write(document);

        Assert.Contains("  components: []\n", text);
        Assert.Empty(VolumeProfileSerializer.Read(text, _schema).Components);
    }

    [Fact]
    public void FloatsAreTheShortestDecimalThatReadsBackTheSame()
    {
        var document = new VolumeProfileDocument(_schema, _folder.File("float.volumeprofile"));
        var undo = new UndoStack();
        undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));
        undo.Execute(VolumeProfileCommands.Set(document, VolumeSamples.All, "floatValue", true, JsonValue.Create(0.1)));
        undo.Execute(VolumeProfileCommands.Set(document, VolumeSamples.All, "floorValue", true, JsonValue.Create(1.0 / 3.0)));
        document.Save();

        var text = File.ReadAllText(document.Path!);
        Assert.Contains("    m_Value: 0.1\n", text);
        Assert.Contains("    m_Value: 0.33333334\n", text);
        // メモリ上の値も、ランタイムが読む 32 bit の値に丸められていて、読み戻した値と同じ
        Assert.Equal((double)0.1f, document.Find(VolumeSamples.All)!.Parameters["floatValue"].Value!.GetValue<double>());
        Assert.Null(VolumeSamples.Difference(document, VolumeProfileSerializer.Load(document.Path!, _schema)));
    }

    [Fact]
    public void TextureReferenceCanBeAPathAnEmptyPathNoneOrAGuid()
    {
        const string guid = "0123456789abcdef0123456789abcdef";
        var document = new VolumeProfileDocument(_schema);
        var undo = new UndoStack();
        undo.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));

        foreach (var (value, expectedLine) in new (JsonNode? Value, string Line)[]
        {
            (JsonValue.Create("Assets/日本語 の/mask.png"), "    m_Value: \"Assets/日本語 の/mask.png\"\n"),
            (JsonValue.Create(string.Empty), "    m_Value: \"\"\n"),
            (null, "    m_Value: {fileID: 0}\n"),
            (new JsonObject { ["guid"] = guid, ["fileID"] = 2800000 }, $"    m_Value: {{fileID: 2800000, guid: {guid}, type: 3}}\n"),
        })
        {
            undo.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.All, "mask", value));

            var text = VolumeProfileSerializer.Write(document);
            Assert.Contains("  m_Mask:\n    m_OverrideState: 0\n" + expectedLine, text);
            var loaded = VolumeProfileSerializer.Read(text, _schema);
            Assert.Null(VolumeSamples.Difference(document, loaded));
            Assert.Equal(text, VolumeProfileSerializer.Write(loaded));
        }
    }

    [Fact]
    public void CurveWithoutKeysIsAnEmptyList()
    {
        var document = new VolumeProfileDocument(_schema);
        new UndoStack().Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All));

        var text = VolumeProfileSerializer.Write(document);

        Assert.Contains("      m_Curve: []\n      m_PreInfinity: 2\n      m_PostInfinity: 2\n", text);
        Assert.Null(VolumeSamples.Difference(document, VolumeProfileSerializer.Read(text, _schema)));
    }

    [Fact]
    public void ParametersMissingFromTheFileTakeTheirSchemaDefaults()
    {
        const string yaml = """
            %YAML 1.1
            %TAG !u! tag:unity3d.com,2011:
            --- !u!114 &11400000
            MonoBehaviour:
              serializedVersion: 1
              m_TypeName: "VolumeProfile"
              components:
              - {fileID: 1}
            --- !u!114 &1
            MonoBehaviour:
              serializedVersion: 1
              m_TypeName: "TestVolumeAll"
              m_FloatValue:
                m_OverrideState: 1
                m_Value: 5
            """;

        var all = VolumeProfileSerializer.Read(yaml.Replace("\r\n", "\n") + "\n", _schema).Find(VolumeSamples.All)!;

        Assert.True(all.Active);
        Assert.Equal(5.0, all.Parameters["floatValue"].Value!.GetValue<double>());
        Assert.Equal("High", all.Parameters["quality"].Value!.GetValue<string>());
        Assert.Equal(9, all.Parameters.Count);
    }

    [Fact]
    public void ExtraTopLevelItemsOfTheProfileAreKept()
    {
        var text = VolumeSamples.SampleText.Replace(
            "  m_TypeName: \"VolumeProfile\"\n", "  m_TypeName: \"VolumeProfile\"\n  m_Name: Look\n", StringComparison.Ordinal);

        var written = VolumeProfileSerializer.Write(VolumeProfileSerializer.Read(text, _schema));

        Assert.Equal(text, written);
    }

    public static TheoryData<string, string, string> BrokenFiles()
    {
        var sample = VolumeSamples.SampleText;
        return new TheoryData<string, string, string>
        {
            { "bool", sample.Replace("  m_Flag:\n    m_OverrideState: 1\n    m_Value: 1\n", "  m_Flag:\n    m_OverrideState: 1\n    m_Value: 2\n", StringComparison.Ordinal), "m_Flag" },
            { "enum", sample.Replace("    m_Value: 2\n  m_Mask", "    m_Value: 9\n  m_Mask", StringComparison.Ordinal), "m_Quality" },
            { "float", sample.Replace("    m_Value: 2.5\n", "    m_Value: abc\n", StringComparison.Ordinal), "m_FloatValue" },
            { "color", sample.Replace("{r: 0.5, g: 1.5, b: 2, a: 0.25}", "{r: 0.5, g: 1.5, b: 2}", StringComparison.Ordinal), "m_Tint" },
            { "version", sample.Replace("  serializedVersion: 1\n  m_TypeName: \"TestVolumeAll\"", "  serializedVersion: 7\n  m_TypeName: \"TestVolumeAll\"", StringComparison.Ordinal), "serializedVersion" },
            { "missing reference", sample.Replace("- {fileID: 6205739338132944610}", "- {fileID: 42}", StringComparison.Ordinal), "42" },
            { "duplicate type", sample.Replace("- {fileID: 6205739338132944610}", "- {fileID: 2672778047316163777}", StringComparison.Ordinal), "TestVolumeAll" },
            { "no profile", sample.Replace("m_TypeName: \"VolumeProfile\"", "m_TypeName: \"Other\"", StringComparison.Ordinal), "VolumeProfile" },
            { "broken yaml", sample.Replace("{x: 0.25, y: 0.75}", "{x: 0.25, y: ", StringComparison.Ordinal), "YAML" },
            { "stray line", "stray\n" + sample, "読めない行" },
            { "bad separator", sample.Replace("--- !u!114 &6205739338132944610", "--- !u!114", StringComparison.Ordinal), "区切り" },
            { "parameter shape", sample.Replace("  m_Strength:\n    m_OverrideState: 1\n    m_Value: 0.75\n", "  m_Strength: 0.75\n", StringComparison.Ordinal), "m_Strength" },
        };
    }

    [Theory]
    [MemberData(nameof(BrokenFiles))]
    public void BrokenFilesAreRejectedWithTheReason(string name, string yaml, string expectedInMessage)
    {
        Assert.NotEqual(VolumeSamples.SampleText, yaml);

        var exception = Assert.Throws<VolumeProfileException>(() => VolumeProfileSerializer.Read(yaml, _schema));

        Assert.Contains(expectedInMessage, exception.Message);
        Assert.False(string.IsNullOrEmpty(name));
    }

    [Fact]
    public void ErrorsInADocumentCarryTheLineOfItsSeparator()
    {
        var yaml = VolumeSamples.SampleText.Replace("    m_Value: 2.5\n", "    m_Value: abc\n", StringComparison.Ordinal);
        var separatorLine = Array.FindIndex(yaml.Split('\n'), line => line.StartsWith("--- !u!114 &2672778047316163777", StringComparison.Ordinal)) + 1;

        var exception = Assert.Throws<VolumeProfileException>(() => VolumeProfileSerializer.Read(yaml, _schema));

        Assert.Equal(separatorLine, exception.Line);
    }

    [Fact]
    public void LoadReadsTheFileAndKeepsItsPath()
    {
        var path = _folder.File("sample.volumeprofile");
        File.WriteAllText(path, VolumeSamples.SampleText, new UTF8Encoding(false));

        var document = VolumeProfileSerializer.Load(path, _schema);

        Assert.Equal(path, document.Path);
        Assert.Equal("sample", document.Name);
        Assert.False(document.IsDirty);
    }

    [Fact]
    public void LoadOfAMissingFileThrowsFileNotFound()
    {
        Assert.Throws<FileNotFoundException>(() => VolumeProfileSerializer.Load(_folder.File("none.volumeprofile"), _schema));
    }
}
