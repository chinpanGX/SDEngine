using SDEngine.Editor.Core.AudioMixer;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

public sealed class AudioMixerEffectViewModelTests
{
    private const long Master = AudioMixerEffectSamples.Master;
    private const long Echo = AudioMixerEffectSamples.Echo;
    private const long Lowpass = AudioMixerEffectSamples.Lowpass;
    private const string Cutoff = AudioMixerEffectSamples.Cutoff;

    public static TheoryData<string, Func<AudioMixerViewModel, bool>> Operations => new()
    {
        { "足す", model => model.AddEffect(Master, "Echo") },
        { "消す", model => model.RemoveEffect(Lowpass) },
        { "知らない加工を消す", model => model.RemoveEffect(AudioMixerEffectSamples.Chorus) },
        { "動かす", model => model.MoveEffect(Lowpass, 0) },
        { "Attenuation を動かす", model => model.MoveEffect(AudioMixerEffectSamples.MasterAttenuation, 3) },
        { "Bypass", model => model.SetEffectBypass(Echo, true) },
        { "値", model => model.SetEffectValue(Lowpass, Cutoff, 1000) },
        { "名前", model => model.ExposeEffectParameter(Lowpass, "Resonance") },
    };

    public static TheoryData<string, Func<AudioMixerViewModel, bool>> Refused => new()
    {
        { "同じ Bypass", model => model.SetEffectBypass(Echo, false) },
        { "同じ値", model => model.SetEffectValue(Lowpass, Cutoff, 800) },
        { "鍵の無い既定値と同じ値", model => model.SetEffectValue(Lowpass, "Resonance", 1) },
        { "収めると同じ値", model => model.SetEffectValue(Echo, "Drymix", 5) },
        { "同じ位置", model => model.MoveEffect(Lowpass, 2) },
        { "知らない種類", model => model.AddEffect(Master, "Chorus") },
        { "Attenuation を消す", model => model.RemoveEffect(AudioMixerEffectSamples.MasterAttenuation) },
        { "NaN", model => model.SetEffectValue(Lowpass, Cutoff, float.NaN) },
        { "名前の付いた項目", model => model.ExposeEffectParameter(Lowpass, Cutoff) },
    };

    private static AudioMixerRig EffectsRig() => new(AudioMixerEffectSamples.Sample());

    [Theory]
    [MemberData(nameof(Operations))]
    public void EveryEffectOperation_IsUndoneOnce(string name, Func<AudioMixerViewModel, bool> operation)
    {
        using var rig = EffectsRig();
        var before = rig.Text;
        Assert.Equal(AudioMixerEffectSamples.Sample(), before);

        Assert.True(operation(rig.Model), name);
        Assert.Equal(1, rig.Undo.UndoCount);
        var after = rig.Text;
        Assert.NotEqual(before, after);

        rig.Undo.Undo();
        Assert.Equal(before, rig.Text);
        rig.Undo.Redo();
        Assert.Equal(after, rig.Text);
    }

    [Theory]
    [MemberData(nameof(Refused))]
    public void OperationsThatChangeNothing_AreNotStacked(string name, Func<AudioMixerViewModel, bool> operation)
    {
        using var rig = EffectsRig();

        Assert.False(operation(rig.Model), name);

        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Equal(AudioMixerEffectSamples.Sample(), rig.Text);
    }

    [Fact]
    public void Effects_AreListedInOrder()
    {
        using var rig = EffectsRig();
        var effects = rig.Group(Master).Effects;

        Assert.Equal(["Echo", "Attenuation", "Lowpass", "Chorus"], effects.Select(effect => effect.Name));
        Assert.Equal([true, false, true, false], effects.Select(effect => effect.CanBypass));
        Assert.Equal([true, false, true, true], effects.Select(effect => effect.CanRemove));
        Assert.Equal([false, true, true, true], effects.Select(effect => effect.CanMoveUp));
        Assert.Equal([true, true, true, false], effects.Select(effect => effect.CanMoveDown));
        // 画面に出さない項目（Max channels）は入れない。Attenuation と知らない加工は、項目を出さない。
        Assert.Equal(["Delay", "Decay", "Drymix", "Wetmix"], effects[0].Parameters.Select(parameter => parameter.Name));
        Assert.Empty(effects[1].Parameters);
        Assert.Empty(effects[3].Parameters);
        Assert.True(rig.Group(AudioMixerEffectSamples.Music).Effects[1].IsBypassed);

        var lowpass = effects[2];
        lowpass.MoveUp();
        Assert.Equal(["Echo", "Lowpass", "Attenuation", "Chorus"], effects.Select(effect => effect.Name));
        // 並びが変わっても、同じ加工の行は作り直さない。
        Assert.Same(lowpass, effects[1]);
        lowpass.MoveDown();
        Assert.Same(lowpass, effects[2]);
        lowpass.IsBypassed = true;
        Assert.True(lowpass.IsBypassed);
        Assert.Same(lowpass, effects[2]);
        lowpass.Remove();
        Assert.Equal(["Echo", "Attenuation", "Chorus"], effects.Select(effect => effect.Name));
        Assert.Equal(4, rig.Undo.UndoCount);

        rig.Group(Master).AddEffect("Highpass");
        Assert.Equal("Highpass", effects[^1].Name);
        Assert.Equal([5000.0, 1.0], effects[^1].Parameters.Select(parameter => parameter.Value));
    }

    [Fact]
    public void ExposedEffectParameter_IsListedRenamedAndRemoved()
    {
        using var rig = new AudioMixerRig();
        var volumes = rig.Model.ExposedParameters.ToList();
        Assert.True(rig.Model.AddEffect(AudioMixerSamples.Master, "Lowpass"));
        var effect = rig.Group(AudioMixerSamples.Master).Effects[^1];
        var parameter = effect.Parameters[0];
        Assert.Equal(Cutoff, parameter.Name);
        Assert.True(parameter.CanExpose);

        parameter.Expose();

        var row = rig.Model.ExposedParameters[^1];
        Assert.Equal("MasterLowpassCutofffreq", row.Name);
        Assert.Equal("Master / Lowpass / Cutoff freq", row.Target);
        Assert.False(parameter.CanExpose);
        Assert.Equal(volumes, rig.Model.ExposedParameters.SkipLast(1));
        Assert.Same(effect, rig.Group(AudioMixerSamples.Master).Effects[^1]);

        Assert.True(rig.Model.RenameExposed(row.Index, "Tone"));
        Assert.Equal("Tone", rig.Model.ExposedParameters[^1].Name);
        Assert.Equal(volumes, rig.Model.ExposedParameters.SkipLast(1));

        Assert.True(rig.Model.Unexpose(row.Index));
        Assert.Equal(volumes, rig.Model.ExposedParameters);
        Assert.True(parameter.CanExpose);
    }

    [Fact]
    public void EffectValue_GoesToTheSelectedSnapshot()
    {
        using var rig = EffectsRig();
        var parameter = rig.Group(Master).Effects[2].Parameters[0];
        Assert.Equal(800, parameter.Value);

        Assert.True(rig.Model.SelectSnapshot(AudioMixerEffectSamples.Dark));
        Assert.Equal(300, parameter.Value);
        Assert.True(rig.Model.SetEffectValue(Lowpass, Cutoff, 1234));
        Assert.True(rig.Model.AddSnapshot());

        Assert.Equal(
            [800f, 1234f, 1234f],
            rig.Data.Snapshots.Select(snapshot => snapshot.EffectValues[AudioMixerEffectSamples.LowpassCutoffKey]));
        Assert.Equal(1234, parameter.Value);
        Assert.True(rig.Model.SelectSnapshot(AudioMixerEffectSamples.Snapshot));
        Assert.Equal(800, parameter.Value);
    }

    [Fact]
    public void PercentParameters_AreShownAsPercent()
    {
        using var rig = EffectsRig();
        var echo = rig.Group(Master).Effects[0];
        var decay = echo.Parameters[1];
        Assert.Equal("%", decay.Unit);
        Assert.Equal(25, decay.Value);

        decay.Value = 50;
        Assert.Equal(0, rig.Undo.UndoCount);
        decay.Commit();
        decay.Commit();

        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.Equal(0.5f, rig.Data.Snapshots[0].EffectValues[AudioMixerEffectSamples.EchoDecayKey]);
        Assert.Contains(AudioMixerEffectSamples.EchoDecayKey + ": 0.5\n", rig.Text, StringComparison.Ordinal);
        Assert.Equal(50, decay.Value);

        // 範囲の外は収める。収めた値が今と同じなら、書かずに表示を戻す。
        decay.Value = 150;
        decay.Commit();
        Assert.Equal(100, decay.Value);
        Assert.Equal(1f, rig.Data.Snapshots[0].EffectValues[AudioMixerEffectSamples.EchoDecayKey]);
        decay.Value = 300;
        decay.Commit();
        Assert.Equal(100, decay.Value);
        Assert.Equal(2, rig.Undo.UndoCount);
    }

    [Fact]
    public void ValuesOutsideTheRange_AreShownAsRead_AndKeylessOnesAreNotEditable()
    {
        using var rig = EffectsRig();
        Assert.True(rig.Model.SelectSnapshot(AudioMixerEffectSamples.Dark));
        var undo = rig.Undo.UndoCount;

        Assert.Equal(9000, rig.Group(Master).Effects[0].Parameters[0].Value);

        var resonance = rig.Group(AudioMixerEffectSamples.Music).Effects[1].Parameters[1];
        Assert.Equal("Resonance", resonance.Name);
        Assert.False(resonance.CanEdit);
        Assert.False(resonance.CanExpose);
        resonance.Value = 5;
        resonance.Commit();
        Assert.Equal(1, resonance.Value);
        Assert.Equal(undo, rig.Undo.UndoCount);
    }
}
