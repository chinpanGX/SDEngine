using System.Text.Json;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// C++ の AudioMixerFileTests と同じ見本（Tests/Data/AudioMixer/effects_sample.mixer）を使う。
internal static class AudioMixerEffectSamples
{
    public const long Master = 24300002;
    public const long Music = 24300010;
    public const long MasterAttenuation = 24400004;
    public const long Echo = 24400030;
    public const long Lowpass = 24400031;
    public const long Chorus = 24400032;
    public const long Highpass = 24400033;
    public const long Snapshot = 24500006;
    public const long Dark = 24500020;
    public const long MissingEffect = 24400999;

    public const string EchoDecayKey = "1e000000000000000000000000000002";
    public const string LowpassCutoffKey = "1f000000000000000000000000000001";
    public const string HighpassCutoffKey = "2a000000000000000000000000000001";
    public const string ChorusDepthKey = "2b000000000000000000000000000001";

    public const string Cutoff = "Cutoff freq";

    public static string Sample()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "AudioMixer", "effects_sample.mixer"));
    }

    public static AudioMixerDocument Document()
    {
        return AudioMixerSerializer.Read(Sample(), "effects_sample.mixer");
    }
}

public sealed class AudioMixerEffectTests
{
    private const long Master = AudioMixerEffectSamples.Master;
    private const long Echo = AudioMixerEffectSamples.Echo;
    private const long Lowpass = AudioMixerEffectSamples.Lowpass;
    private const long Snapshot = AudioMixerEffectSamples.Snapshot;
    private const long Dark = AudioMixerEffectSamples.Dark;
    private const string Cutoff = AudioMixerEffectSamples.Cutoff;

    public static TheoryData<string, Func<AudioMixerDocument, AudioMixerData, AudioMixerData>> BadEdits => new()
    {
        { "無い加工を消す", (_, data) => AudioMixerEffectEdit.RemoveEffect(data, AudioMixerEffectSamples.MissingEffect) },
        { "無い加工を動かす", (_, data) => AudioMixerEffectEdit.MoveEffect(data, AudioMixerEffectSamples.MissingEffect, 0) },
        { "無い加工の Bypass", (_, data) => AudioMixerEffectEdit.SetEffectBypass(data, AudioMixerEffectSamples.MissingEffect, true) },
        { "Attenuation を消す", (_, data) => AudioMixerEffectEdit.RemoveEffect(data, AudioMixerEffectSamples.MasterAttenuation) },
        { "負の添字", (_, data) => AudioMixerEffectEdit.MoveEffect(data, Lowpass, -1) },
        { "範囲の外の添字", (_, data) => AudioMixerEffectEdit.MoveEffect(data, Lowpass, 4) },
        { "NaN", (_, data) => AudioMixerEffectEdit.SetEffectValue(data, Lowpass, Cutoff, Snapshot, float.NaN) },
        { "無限大", (_, data) => AudioMixerEffectEdit.SetEffectValue(data, Lowpass, Cutoff, Snapshot, float.PositiveInfinity) },
        { "無い Snapshot", (_, data) => AudioMixerEffectEdit.SetEffectValue(data, Lowpass, Cutoff, AudioMixerSamples.MissingSnapshot, 100) },
        { "無い項目", (_, data) => AudioMixerEffectEdit.SetEffectValue(data, Lowpass, "Delay", Snapshot, 100) },
        { "画面に出さない項目", (_, data) => AudioMixerEffectEdit.SetEffectValue(data, Echo, "Max channels", Snapshot, 2) },
        { "鍵の無い項目", (_, data) => AudioMixerEffectEdit.SetEffectValue(data, AudioMixerEffectSamples.Highpass, "Resonance", Snapshot, 2) },
        { "名前の付いた項目", (_, data) => AudioMixerEffectEdit.ExposeEffectParameter(data, Lowpass, Cutoff) },
        { "鍵の無い項目に名前", (_, data) => AudioMixerEffectEdit.ExposeEffectParameter(data, AudioMixerEffectSamples.Highpass, "Resonance") },
        { "知らない加工の Bypass", (_, data) => AudioMixerEffectEdit.SetEffectBypass(data, AudioMixerEffectSamples.Chorus, true) },
        { "Attenuation の Bypass", (_, data) => AudioMixerEffectEdit.SetEffectBypass(data, AudioMixerEffectSamples.MasterAttenuation, true) },
        { "無いグループに足す", (document, data) => AudioMixerEffectEdit.AddEffect(data, AudioMixerSamples.MissingGroup, document.NewEffect("Echo")) },
        {
            "知らない加工を足す",
            (_, data) => AudioMixerEffectEdit.AddEffect(data, Master, new AudioMixerNewEffect(1, "Chorus", "a", "b", new Dictionary<string, string>()))
        },
        {
            "Attenuation を足す",
            (_, data) => AudioMixerEffectEdit.AddEffect(
                data, Master, new AudioMixerNewEffect(1, AudioMixerEffectTypes.Attenuation, "a", "b", new Dictionary<string, string>()))
        },
    };

    [Fact]
    public void Read_KeepsTheOrderTheValuesAndTheNames()
    {
        var data = AudioMixerEffectSamples.Document().Data;

        Assert.Equal(["Echo", "Attenuation", "Lowpass", "Chorus"], data.Groups[0].Effects.Select(effect => effect.TypeName));
        Assert.Equal(
            [Echo, AudioMixerEffectSamples.MasterAttenuation, Lowpass, AudioMixerEffectSamples.Chorus],
            data.Groups[0].Effects.Select(effect => effect.FileId));
        Assert.Equal(["Attenuation", "Highpass"], data.Groups[1].Effects.Select(effect => effect.TypeName));
        Assert.Equal([false, true], data.Groups[1].Effects.Select(effect => effect.IsBypassed));
        // 知らない加工の項目は持たない。鍵の無い項目（Highpass の Resonance）も持たない。
        Assert.Empty(data.Groups[0].Effects[3].ParameterGuids);
        Assert.Equal([Cutoff], data.Groups[1].Effects[1].ParameterGuids.Keys);
        Assert.Equal(5, data.Groups[0].Effects[0].ParameterGuids.Count);

        // 画面に出さない項目（Max channels）と、知らない加工の値は持たない。
        Assert.Equal(4, data.Snapshots[0].EffectValues.Count);
        Assert.Equal(250, data.Snapshots[0].EffectValues["1e000000000000000000000000000001"]);
        Assert.Equal(0.25f, data.Snapshots[0].EffectValues[AudioMixerEffectSamples.EchoDecayKey]);
        Assert.Equal(800, data.Snapshots[0].EffectValues[AudioMixerEffectSamples.LowpassCutoffKey]);
        // 範囲の外の値は、読んだまま持つ。
        Assert.Equal(9000, data.Snapshots[1].EffectValues["1e000000000000000000000000000001"]);
        Assert.Equal(120, data.Snapshots[1].EffectValues[AudioMixerEffectSamples.HighpassCutoffKey]);

        Assert.Equal(["MasterVolume", "Cutoff", "EchoDelay", "Depth"], data.ExposedParameters.Select(parameter => parameter.Name));
        Assert.Equal<long?>([Master, null, null, null], data.ExposedParameters.Select(parameter => parameter.Group));
        Assert.Equal(
            [null, AudioMixerEffectSamples.LowpassCutoffKey, "1e000000000000000000000000000001", null],
            data.ExposedParameters.Select(parameter => parameter.EffectParameterGuid));
    }

    [Theory]
    [InlineData("m_Effects: 5", "m_Effects:\n  - {fileID: 24400030}\n  - {fileID: 24400004}\n  - {fileID: 24400031}\n  - {fileID: 24400032}")]
    [InlineData("- {fileID: abc}\n  - {fileID: 24400004}", "- {fileID: 24400030}\n  - {fileID: 24400004}")]
    [InlineData("m_Parameters: 3\n  m_SendTarget: {fileID: 0}\n  m_EnableWetMix: 0\n  m_Bypass: 1", "m_Parameters:\n  - m_ParameterName: Cutoff freq\n    m_GUID: 2a000000000000000000000000000001\n  m_SendTarget: {fileID: 0}\n  m_EnableWetMix: 0\n  m_Bypass: 1")]
    [InlineData("m_Bypass: yes", "m_Bypass: 1")]
    [InlineData("1f000000000000000000000000000001: .nan", "1f000000000000000000000000000001: 800")]
    [InlineData("1f000000000000000000000000000001: abc", "1f000000000000000000000000000001: 800")]
    public void Read_RefusesBrokenEffects(string broken, string original)
    {
        var sample = AudioMixerEffectSamples.Sample();
        Assert.Contains(original, sample, StringComparison.Ordinal);

        Assert.Throws<AudioMixerException>(() => AudioMixerSerializer.Read(sample.Replace(original, broken, StringComparison.Ordinal)));
    }

    [Fact]
    public void Read_DropsMissingAndRepeatedEffects_AndKeepsThemInTheFile()
    {
        // 無い加工と、Master が先に読んだ加工を、Music の並びに足す。
        var yaml = AudioMixerEffectSamples.Sample().Replace(
            "  - {fileID: 24400011}\n", "  - {fileID: 24400011}\n  - {fileID: 24400777}\n  - {fileID: 24400031}\n", StringComparison.Ordinal);

        var document = AudioMixerSerializer.Read(yaml);

        Assert.Equal([24400011, AudioMixerEffectSamples.Highpass], document.Data.Groups[1].Effects.Select(effect => effect.FileId));
        Assert.Equal(yaml, AudioMixerSerializer.Write(document));
    }

    [Fact]
    public void RoundTrip_KeepsUntouchedEffects()
    {
        var sample = AudioMixerEffectSamples.Sample();

        Assert.Equal(sample, AudioMixerSerializer.Write(AudioMixerSerializer.Read(sample)));
    }

    [Fact]
    public void EffectEdits_SurviveSaveAndReload()
    {
        var document = AudioMixerEffectSamples.Document();
        void Edit(Func<AudioMixerData, AudioMixerData> change) => AudioMixerCommands.Set(document, "Edit", change).Do();

        // 読んだグループ。
        var lowpass = document.NewEffect("Lowpass");
        Edit(data => AudioMixerEffectEdit.AddEffect(data, Master, lowpass));
        Edit(data => AudioMixerEdit.Unexpose(data, 1));
        Edit(data => AudioMixerEffectEdit.ExposeEffectParameter(data, Lowpass, Cutoff));
        Edit(data => AudioMixerEffectEdit.ExposeEffectParameter(data, lowpass.FileId, Cutoff));
        Edit(data => AudioMixerEffectEdit.SetEffectValue(data, lowpass.FileId, Cutoff, Dark, 1234));
        Edit(data => AudioMixerEffectEdit.SetEffectValue(data, Echo, "Decay", Snapshot, 0.75f));
        // 範囲に収める。
        Edit(data => AudioMixerEffectEdit.SetEffectValue(data, Lowpass, "Resonance", Snapshot, 50));
        Edit(data => AudioMixerEffectEdit.SetEffectBypass(data, Echo, true));
        Edit(data => AudioMixerEffectEdit.MoveEffect(data, lowpass.FileId, 0));
        Edit(data => AudioMixerEffectEdit.RemoveEffect(data, AudioMixerEffectSamples.Highpass));
        Edit(data => AudioMixerEffectEdit.RemoveEffect(data, AudioMixerEffectSamples.Chorus));
        // 足したグループ。
        var group = document.NewGroup();
        var echo = document.NewEffect("Echo");
        Edit(data => AudioMixerEdit.AddGroup(data, Master, group));
        Edit(data => AudioMixerEffectEdit.AddEffect(data, group.FileId, echo));
        Edit(data => AudioMixerEffectEdit.MoveEffect(data, echo.FileId, 0));
        Edit(data => AudioMixerEffectEdit.SetEffectValue(data, echo.FileId, "Delay", Snapshot, 100));
        Edit(data => AudioMixerEffectEdit.ExposeEffectParameter(data, echo.FileId, "Delay"));

        var text = AudioMixerSerializer.Write(document);
        var reloaded = AudioMixerSerializer.Read(text);
        var read = reloaded.Data;

        Assert.Equal(
            [lowpass.FileId, Echo, AudioMixerEffectSamples.MasterAttenuation, Lowpass],
            read.Groups[0].Effects.Select(effect => effect.FileId));
        Assert.Equal(["Lowpass", "Echo", "Attenuation", "Lowpass"], read.Groups[0].Effects.Select(effect => effect.TypeName));
        Assert.Equal([false, true, false, false], read.Groups[0].Effects.Select(effect => effect.IsBypassed));
        Assert.Equal(["Attenuation"], read.Groups.Single(item => item.FileId == AudioMixerEffectSamples.Music).Effects.Select(effect => effect.TypeName));
        var added = read.Groups.Single(item => item.FileId == group.FileId);
        Assert.Equal([echo.FileId, group.AttenuationFileId], added.Effects.Select(effect => effect.FileId));
        Assert.Equal(["Echo", "Attenuation"], added.Effects.Select(effect => effect.TypeName));
        Assert.Equal(echo.ParameterGuids, added.Effects[0].ParameterGuids);
        Assert.Contains("m_ParameterName: Max channels", text, StringComparison.Ordinal);

        Assert.Equal(1234, read.Snapshots[1].EffectValues[lowpass.ParameterGuids[Cutoff]]);
        Assert.False(read.Snapshots[0].EffectValues.ContainsKey(lowpass.ParameterGuids[Cutoff]));
        Assert.Equal(0.75f, read.Snapshots[0].EffectValues[AudioMixerEffectSamples.EchoDecayKey]);
        Assert.Equal(10, read.Snapshots[0].EffectValues["1f000000000000000000000000000002"]);
        Assert.Equal(100, read.Snapshots[0].EffectValues[echo.ParameterGuids["Delay"]]);
        Assert.Equal(800, read.Snapshots[0].EffectValues[AudioMixerEffectSamples.LowpassCutoffKey]);

        Assert.Equal(
            ["MasterVolume", "EchoDelay", "MasterLowpassCutofffreq", "MasterLowpassCutofffreq 1", "NewGroupEchoDelay"],
            read.ExposedParameters.Select(parameter => parameter.Name));
        Assert.Equal(
            [null, "1e000000000000000000000000000001", AudioMixerEffectSamples.LowpassCutoffKey, lowpass.ParameterGuids[Cutoff], echo.ParameterGuids["Delay"]],
            read.ExposedParameters.Select(parameter => parameter.EffectParameterGuid));

        // 消した加工の 244、鍵、名前が残らない。
        Assert.DoesNotContain($"&{AudioMixerEffectSamples.Highpass}", text, StringComparison.Ordinal);
        Assert.DoesNotContain($"&{AudioMixerEffectSamples.Chorus}", text, StringComparison.Ordinal);
        Assert.DoesNotContain(AudioMixerEffectSamples.HighpassCutoffKey, text, StringComparison.Ordinal);
        Assert.DoesNotContain(AudioMixerEffectSamples.ChorusDepthKey, text, StringComparison.Ordinal);
        Assert.DoesNotContain("Depth", text, StringComparison.Ordinal);
        Assert.Equal(text, AudioMixerSerializer.Write(reloaded));
    }

    [Fact]
    public void RemovingAGroup_RemovesItsEffectsValuesAndNames()
    {
        var document = AudioMixerEffectSamples.Document();
        AudioMixerCommands.Set(
            document, "Expose", data => AudioMixerEffectEdit.ExposeEffectParameter(data, AudioMixerEffectSamples.Highpass, Cutoff)).Do();
        Assert.Equal("MusicHighpassCutofffreq", document.Data.ExposedParameters[^1].Name);

        AudioMixerCommands.Set(document, "Remove", data => AudioMixerEdit.RemoveGroup(data, AudioMixerEffectSamples.Music)).Do();

        Assert.DoesNotContain(document.Data.ExposedParameters, parameter => parameter.Name == "MusicHighpassCutofffreq");
        Assert.False(document.Data.Snapshots[1].EffectValues.ContainsKey(AudioMixerEffectSamples.HighpassCutoffKey));
        var text = AudioMixerSerializer.Write(document);
        Assert.DoesNotContain($"&{AudioMixerEffectSamples.Highpass}", text, StringComparison.Ordinal);
        Assert.DoesNotContain(AudioMixerEffectSamples.HighpassCutoffKey, text, StringComparison.Ordinal);
    }

    [Theory]
    [MemberData(nameof(BadEdits))]
    public void EffectEdits_RefuseBadInput(string name, Func<AudioMixerDocument, AudioMixerData, AudioMixerData> change)
    {
        var document = AudioMixerEffectSamples.Document();
        var before = document.Data;
        var command = AudioMixerCommands.Set(document, name, data => change(document, data));

        Assert.Throws<AudioMixerEditException>(command.Do);

        Assert.Same(before, document.Data);
        Assert.Equal(AudioMixerEffectSamples.Sample(), AudioMixerSerializer.Write(document));
    }

    [Fact]
    public void ReverbValues_SurviveSaveAndReload()
    {
        var document = AudioMixerEffectSamples.Document();
        void Edit(Func<AudioMixerData, AudioMixerData> change) => AudioMixerCommands.Set(document, "Edit", change).Do();
        // 14 項目とも、既定値と違い、範囲の中の値。
        (string Name, float Value)[] values =
        [
            ("Dry Level", -2000), ("Room", -500), ("Room HF", -1000), ("Decay Time", 1.5f), ("Decay HF Ratio", 0.8f),
            ("Reflections", -700), ("Reflect Delay", 0.03f), ("Reverb", 300), ("Reverb Delay", 0.05f), ("Diffusion", 80),
            ("Density", 60), ("HF Reference", 4000), ("Room LF", -1500), ("LF Reference", 400),
        ];

        var reverb = document.NewEffect("SFX Reverb");
        Edit(data => AudioMixerEffectEdit.AddEffect(data, Master, reverb));
        foreach (var (name, value) in values)
        {
            Edit(data => AudioMixerEffectEdit.SetEffectValue(data, reverb.FileId, name, Snapshot, value));
        }

        Edit(data => AudioMixerEffectEdit.ExposeEffectParameter(data, reverb.FileId, "Decay Time"));

        var text = AudioMixerSerializer.Write(document);
        var read = AudioMixerSerializer.Read(text).Data;

        var effect = read.Groups[0].Effects.Single(item => item.FileId == reverb.FileId);
        Assert.Equal("SFX Reverb", effect.TypeName);
        Assert.Equal(values.Select(item => item.Name), AudioMixerEffectTypes.Find("SFX Reverb")!.Parameters.Select(info => info.Name));
        Assert.Equal(reverb.ParameterGuids, effect.ParameterGuids);
        foreach (var (name, value) in values)
        {
            Assert.Equal(value, read.Snapshots[0].EffectValues[reverb.ParameterGuids[name]]);
        }

        var exposed = read.ExposedParameters.Single(parameter => parameter.EffectParameterGuid == reverb.ParameterGuids["Decay Time"]);
        Assert.Equal("MasterSFXReverbDecayTime", exposed.Name);
    }

    // C++ のテスト「audio mixer effect types: match the shared table」と同じファイルと比べる。
    [Fact]
    public void EffectTypes_MatchTheSharedTable()
    {
        using var json = JsonDocument.Parse(RepoFile.Read(Path.Combine("Tests", "Data", "AudioMixer", "effect_types.json")));
        var expected = json.RootElement.EnumerateArray()
            .Select(type => (
                Name: type.GetProperty("name").GetString(),
                Parameters: string.Join(
                    ",",
                    type.GetProperty("parameters").EnumerateArray()
                        .Select(parameter => $"{parameter.GetProperty("name").GetString()}={parameter.GetProperty("default").GetSingle()}"))))
            .ToList();

        var actual = AudioMixerEffectTypes.All
            .Select(type => (
                Name: (string?)type.Name,
                Parameters: string.Join(",", type.Parameters.Where(info => info.IsShown).Select(info => $"{info.Name}={info.Default}"))))
            .ToList();

        Assert.Equal(expected, actual);
        Assert.Equal(["Delay", "Decay", "Max channels", "Drymix", "Wetmix"], AudioMixerEffectTypes.Find("Echo")!.Parameters.Select(info => info.Name));
    }
}
