using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Debugger;

/// <summary>
/// パネルの定義（<c>DebugGetPanels</c> の <c>definitions</c> の 1 要素）から、ウィジェットの ViewModel の並びを作る（FR-DBG-01）。
/// enum、bool、int、float は、定義から <see cref="ComponentSchema"/> と <see cref="ComponentData"/> を作り、
/// <see cref="InspectorViewModelBuilder.Build(SchemaDocument, ComponentData)"/> の <c>Rows</c> から Inspector と同じ部品を取る
/// （<c>FieldViewModel</c> は直接作らない。FR-INS-03）。ボタン、読み取り専用の値、表、折れ線グラフはここで作る。
/// Render Graph 用の行列表示（<c>renderGraphMatrix</c>）は、<see cref="RenderGraphViewerViewModel"/>（FR-DBG-04）にする。
/// 中身のグラフの情報は、<c>DebugValues</c> ではなく <c>RenderGraphSnapshot</c> イベント（FR-RG-06）で届く。
/// </summary>
public static class DebugWidgetViewModelFactory
{
    private const string ComponentTypeName = "DebugPanel";

    /// <summary>
    /// 作った並び（定義の順）と、値の入れ物。<see cref="Inspector"/> は、値のウィジェットが 1 つも無いとき null。
    /// 使い終わったら Dispose する。
    /// </summary>
    public sealed class Result : IDisposable
    {
        internal Result(
            IReadOnlyList<object> widgets, ComponentInspectorViewModel? inspector, IReadOnlyList<IDebugValueTarget> targets)
        {
            Widgets = widgets;
            Inspector = inspector;
            Targets = targets;
        }

        public IReadOnlyList<object> Widgets { get; }

        public ComponentInspectorViewModel? Inspector { get; }

        /// <summary><c>DebugValues</c> を受けるウィジェット（<c>FieldRowViewModel</c> は <see cref="Inspector"/> 経由で受けるので含まない）。</summary>
        internal IReadOnlyList<IDebugValueTarget> Targets { get; }

        public void Dispose()
        {
            Inspector?.Dispose();
        }
    }

    /// <param name="definition">パネルの定義（<c>name</c> と <c>widgets</c> を持つオブジェクト）。</param>
    /// <param name="invoke">ボタンが押されたときに呼ぶ（引数は widget_id）。</param>
    /// <param name="setRenderGraphLive">Render Graph Viewer の Live / Paused が変わったときに呼ぶ（引数は Live か）。</param>
    /// <exception cref="InvalidDataException">定義の形が正しくないとき。</exception>
    public static Result Create(JsonObject definition, Action<string> invoke, Action<bool>? setRenderGraphLive = null)
    {
        var widgetDefinitions = (definition["widgets"] as JsonArray
            ?? throw new InvalidDataException("パネルの定義に widgets が無い"))
            .Select(widget => widget as JsonObject ?? throw new InvalidDataException("widgets に null がある"))
            .ToList();

        var valueFields = new JsonArray();
        var enums = new JsonArray();
        foreach (var widget in widgetDefinitions.Where(IsValueWidget))
        {
            valueFields.Add(ToFieldSchema(widget, enums));
        }

        ComponentInspectorViewModel? inspector = null;
        var rowsByName = new Dictionary<string, FieldRowViewModel>();
        if (valueFields.Count > 0)
        {
            var document = SchemaDocument.Parse(new JsonObject
            {
                ["schemaHash"] = "debug",
                ["components"] = new JsonArray(new JsonObject { ["type"] = ComponentTypeName, ["fields"] = valueFields }),
                ["enums"] = enums,
            }.ToJsonString());
            var data = ComponentData.CreateDefault(document, ComponentTypeName);
            inspector = InspectorViewModelBuilder.Build(document, data);
            foreach (var row in inspector.Rows.OfType<FieldRowViewModel>())
            {
                rowsByName[row.Name] = row;
            }
        }

        var widgets = new List<object>();
        var targets = new List<IDebugValueTarget>();
        foreach (var widget in widgetDefinitions)
        {
            var name = RequiredString(widget, "name");
            if (IsValueWidget(widget))
            {
                widgets.Add(rowsByName[name]);
                continue;
            }
            var created = CreateOther(widget, name, invoke, setRenderGraphLive);
            if (created is null)
            {
                continue;
            }
            widgets.Add(created);
            if (created is IDebugValueTarget target)
            {
                targets.Add(target);
            }
        }
        return new Result(widgets, inspector, targets);
    }

    private static object? CreateOther(JsonObject widget, string name, Action<string> invoke, Action<bool>? setRenderGraphLive)
    {
        var meta = widget["meta"] as JsonObject;
        switch (OptionalString(widget, "widget"))
        {
            case "button":
                return new ButtonWidgetViewModel(name, OptionalString(meta, "tooltip"), () => invoke(name));
            case "readonly":
                return new ReadOnlyValueWidgetViewModel(name, OptionalString(widget, "ftype"), OptionalString(meta, "unit"));
            case "table":
                var columns = (widget["columns"] as JsonArray ?? [])
                    .Select(column => new DebugTableColumn(
                        RequiredString(column as JsonObject ?? throw new InvalidDataException("columns に null がある"), "name"),
                        OptionalString(column as JsonObject, "ftype")))
                    .ToList();
                return new TableWidgetViewModel(name, columns);
            case "lineGraph":
                return new LineGraphWidgetViewModel(name, widget["length"]?.GetValue<int>() ?? 0);
            case "renderGraphMatrix":
                var viewer = new RenderGraphViewerViewModel();
                viewer.LiveChanged += live => setRenderGraphLive?.Invoke(live);
                return viewer;
            case var unknown:
                throw new InvalidDataException($"知らないウィジェットの種類: {unknown}（{name}）");
        }
    }

    // widget を持たないものは、型情報と同じ ftype で表す値のウィジェット（enum、bool、int、float）。
    private static bool IsValueWidget(JsonObject widget)
    {
        return widget["widget"] is null;
    }

    // 型情報のフィールドと同じ語彙（name、ftype、enum、default、meta、visibleIf）。
    private static JsonObject ToFieldSchema(JsonObject widget, JsonArray enums)
    {
        var name = RequiredString(widget, "name");
        var fieldType = RequiredString(widget, "ftype");
        var field = new JsonObject { ["name"] = name, ["ftype"] = fieldType };
        JsonNode? defaultValue = widget["default"]?.DeepClone();
        switch (fieldType)
        {
            case "enum":
                var enumName = RequiredString(widget, "enum");
                field["enum"] = enumName;
                var values = new JsonArray();
                var index = 0;
                var firstName = "";
                foreach (var value in widget["enumValues"] as JsonArray ?? [])
                {
                    var valueName = value?.GetValue<string>() ?? throw new InvalidDataException("enumValues に null がある");
                    firstName = index == 0 ? valueName : firstName;
                    values.Add(new JsonObject { ["name"] = valueName, ["value"] = index++ });
                }
                enums.Add(new JsonObject { ["name"] = enumName, ["values"] = values });
                defaultValue ??= firstName;
                break;
            case "bool":
                defaultValue ??= false;
                break;
            case "int":
                defaultValue ??= 0;
                break;
            case "float":
                defaultValue ??= 0f;
                break;
            default:
                throw new InvalidDataException($"値のウィジェットで使えない ftype: {fieldType}（{name}）");
        }
        field["default"] = defaultValue;
        if (widget["meta"] is JsonObject meta)
        {
            field["meta"] = meta.DeepClone();
        }
        if (widget["visibleIf"] is { } visibleIf)
        {
            field["visibleIf"] = visibleIf.DeepClone();
        }
        return field;
    }

    private static string RequiredString(JsonObject json, string key)
    {
        return json[key] is JsonValue value && value.TryGetValue<string>(out var text)
            ? text
            : throw new InvalidDataException($"文字列の項目 \"{key}\" が無い");
    }

    private static string OptionalString(JsonObject? json, string key)
    {
        return json?[key] is JsonValue value && value.TryGetValue<string>(out var text) ? text : "";
    }
}
