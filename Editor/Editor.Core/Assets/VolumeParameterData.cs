using System.Text.Json.Nodes;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Volume のパラメータ 1 つ（Unity の VolumeParameter）の、override のチェックと値。
/// 値は型情報の既定値（<c>{"override", "value"}</c> の value）と同じ形の JsonNode（Curve は <c>{keys, preInfinity, postInfinity}</c>）。
/// 編集は <see cref="VolumeProfileDocument"/> が行う（Undo のコマンド経由）。
/// </summary>
public sealed class VolumeParameterData
{
    public VolumeParameterData(bool overrideState, JsonNode? value)
    {
        OverrideState = overrideState;
        Value = value;
    }

    public bool OverrideState { get; internal set; }

    public JsonNode? Value { get; internal set; }

    public VolumeParameterData Clone()
    {
        return new VolumeParameterData(OverrideState, Value?.DeepClone());
    }
}
