using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>Runtime.exe が書く形の、スクリプトの型の schema.json の見本（Health と、その 2 つのフィールド）。</summary>
internal static class ScriptSchemaSample
{
    public const string TypeName = "Health";

    public static readonly string[] FieldNames = ["value", "regenPerSecond"];

    public const string Json = """
        {
          "schemaHash": "0123456789abcdef",
          "components": [
            {
              "category": "Script", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "Health",
              "fields": [
                { "default": 100.0, "ftype": "float", "meta": {}, "name": "value" },
                { "default": 1.0, "ftype": "float", "meta": {}, "name": "regenPerSecond" }
              ]
            }
          ],
          "volumeOverrides": [],
          "enums": [],
          "structs": []
        }
        """;

    /// <summary>プロジェクトのフォルダに、見本の schema.json を置く。</summary>
    public static void WriteTo(string projectDir)
    {
        var path = SchemaDocument.ProjectSchemaPath(projectDir);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, Json);
    }
}
