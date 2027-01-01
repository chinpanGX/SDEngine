namespace SDEngine.Editor.Core.Assets;

/// <summary>加工の項目 1 つ。値は、どれもファイルの中の値。</summary>
/// <param name="Name">ファイルの中の名前（<c>m_ParameterName</c>）。画面にも、この名前を出す。</param>
/// <param name="Unit">欄の横に出す単位。無ければ空。</param>
/// <param name="Scale">画面の値 ÷ ファイルの値。割合は 100。</param>
/// <param name="IsShown">偽の項目は、ファイルに書くだけで、画面に出さず、鳴り方にも使わない。</param>
public sealed record AudioMixerParameterInfo(
    string Name, string Unit, float Default, float Min, float Max, float Scale = 1, bool IsShown = true);

/// <summary>加工の種類 1 つ。</summary>
/// <param name="Name">ファイルの中の名前（<c>m_EffectName</c>）。</param>
/// <param name="Parameters">新しい加工に書く順。</param>
public sealed record AudioMixerEffectType(string Name, IReadOnlyList<AudioMixerParameterInfo> Parameters);

/// <summary>エディタが知っている加工の表。ランタイム側の表と、名前、順、既定値を同じにする（違うと、表示と鳴り方が違うため）。</summary>
public static class AudioMixerEffectTypes
{
    /// <summary>グループの音量を掛ける位置を表す加工。どのグループにも 1 つあり、消せない。</summary>
    public const string Attenuation = "Attenuation";

    private const float PercentScale = 100;

    /// <summary>足せる加工。並びは、メニューの順。</summary>
    public static IReadOnlyList<AudioMixerEffectType> All { get; } =
    [
        new("Lowpass", [new("Cutoff freq", "Hz", 5000, 10, 22000), new("Resonance", string.Empty, 1, 1, 10)]),
        new("Highpass", [new("Cutoff freq", "Hz", 5000, 10, 22000), new("Resonance", string.Empty, 1, 1, 10)]),
        new("Echo",
        [
            new("Delay", "ms", 500, 1, 5000),
            new("Decay", "%", 0, 0, 1, PercentScale),
            new("Max channels", string.Empty, 0, 0, 16, IsShown: false),
            new("Drymix", "%", 1, 0, 1, PercentScale),
            new("Wetmix", "%", 1, 0, 1, PercentScale),
        ]),
        new("SFX Reverb",
        [
            new("Dry Level", "mB", 0, -10000, 0),
            new("Room", "mB", -10000, -10000, 0),
            new("Room HF", "mB", 0, -10000, 0),
            new("Decay Time", "s", 1, 0.1f, 20),
            new("Decay HF Ratio", string.Empty, 0.5f, 0.1f, 2),
            new("Reflections", "mB", -10000, -10000, 1000),
            new("Reflect Delay", "s", 0.02f, 0, 0.3f),
            new("Reverb", "mB", 0, -10000, 2000),
            new("Reverb Delay", "s", 0.04f, 0, 0.1f),
            new("Diffusion", "%", 100, 0, 100),
            new("Density", "%", 100, 0, 100),
            new("HF Reference", "Hz", 5000, 20, 20000),
            new("Room LF", "mB", 0, -10000, 0),
            new("LF Reference", "Hz", 250, 20, 1000),
        ]),
    ];

    /// <summary>知らない名前と Attenuation は null。</summary>
    public static AudioMixerEffectType? Find(string name)
    {
        return All.FirstOrDefault(type => type.Name == name);
    }

    /// <summary>画面に出す項目。知らない加工、知らない項目、出さない項目は null。</summary>
    public static AudioMixerParameterInfo? FindShown(string effect, string parameter)
    {
        return Find(effect)?.Parameters.FirstOrDefault(info => info.IsShown && info.Name == parameter);
    }
}
