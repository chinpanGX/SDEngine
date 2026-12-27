using System.Numerics;
using SDEngine.Editor.Core.Mathematics;

namespace SDEngine.Editor.Core.Data;

/// <summary>
/// Rect Transform の手書きの型付きの窓口。中身は ComponentData を読む。
/// 編集は、通知と Undo のために SceneDocument の API を通すので、ここには書き込みを置かない。
/// </summary>
public sealed class RectTransformView
{
    public const string TypeName = "RectTransform";

    public const string AnchorMinField = "anchorMin";
    public const string AnchorMaxField = "anchorMax";
    public const string PivotField = "pivot";
    public const string AnchoredPositionField = "anchoredPosition";
    public const string SizeDeltaField = "sizeDelta";

    private readonly ComponentData _data;

    public RectTransformView(ComponentData data)
    {
        if (data.TypeName != TypeName)
        {
            throw new ArgumentException($"{TypeName} でないコンポーネント: {data.TypeName}", nameof(data));
        }
        _data = data;
    }

    /// <summary>形が違う、または無いフィールドは、型情報の既定値で読む。</summary>
    public RectTransformValues Values => new(
        Read(AnchorMinField, 0.5f, 0.5f), Read(AnchorMaxField, 0.5f, 0.5f), Read(PivotField, 0.5f, 0.5f),
        Read(AnchoredPositionField, 0, 0), Read(SizeDeltaField, 100, 100));

    private Vector2 Read(string field, float x, float y)
    {
        var values = JsonVectors.Read(_data.Get(field), 2, [x, y]);
        return new Vector2(values[0], values[1]);
    }
}
