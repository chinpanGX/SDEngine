using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// 画面からは編集しない、Volume のパラメータの値の表示（FR-INS-06 の決めたこと 3）。Curve（キーの数）が使う。
/// 値は <see cref="VolumeParameterViewModel.SetValue"/> で変えられる。Curve の画面からの編集は FR-INS-10 で足す。
/// Texture は FR-INS-07 で <see cref="AssetReferenceFieldViewModel"/> に替わった（D-VOL-11）。
/// </summary>
public sealed class VolumeReadOnlyFieldViewModel : FieldRowViewModel
{
    internal VolumeReadOnlyFieldViewModel(FieldViewModel field) : base(field)
    {
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>
    /// 見せる文字。Texture は、パスか「None (Texture)」（Unity の欄の表記）。Curve は、キーの数（「2 keys」）。
    /// パスでなく GUID で指しているとき（FR-PRJ-05 のあと）は、GUID。
    /// </summary>
    public string Text
    {
        get
        {
            var value = Field.Value;
            if (Field.Schema.FieldType == "curve")
            {
                var count = (value as JsonObject)?["keys"] is JsonArray keys ? keys.Count : 0;
                return count == 1 ? "1 key" : $"{count} keys";
            }
            var assetType = Field.Reference?.AssetType ?? string.Empty;
            return value switch
            {
                JsonValue text when text.TryGetValue<string>(out var path) && path.Length > 0 => path,
                JsonObject reference when reference["guid"] is JsonValue guid && guid.TryGetValue<string>(out var id) => id,
                _ => assetType.Length > 0 ? $"None ({assetType})" : "None",
            };
        }
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            OnPropertyChanged(nameof(Text));
        }
    }
}
