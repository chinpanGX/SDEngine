using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// 行の編集を、シーンのコンポーネント（<c>SetFieldsCommand</c>）でなく、別の入れ物（Volume Profile）に書くための窓口。
/// <see cref="ComponentInspectorViewModel"/> が、確定とスライダーのドラッグで使う。値の読み書きの対象になるデータ
/// （<c>ComponentData</c>）は、入れ物の写しで、入れ物の変更を受けて持ち主が写し直す。
/// </summary>
internal interface IFieldEditSink
{
    UndoStack Undo { get; }

    /// <summary>書き込み先が編集を受け付けるか。偽のとき、欄は使えず、確定もドラッグも書かない。</summary>
    bool CanEdit => true;

    /// <summary>フィールドの値（Volume のフィールドは value）を変えるコマンド。override は変えない。</summary>
    IUndoableCommand CreateSetValue(FieldViewModel field, JsonNode? value);
}
