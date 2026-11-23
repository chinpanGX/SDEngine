using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// パスで保存した参照を、読み込むときに GUID に直す（D-VOL-11、FR-PRJ-05 の決めたこと 3、4）。対象は、Volume の Profile の参照と、
/// Profile の Texture のパラメータ。Mesh Filter のメッシュと Mesh Renderer のマテリアルは、初めから GUID で持つので対象にしない（FR-ECS-04）。
/// シーンのファイルを読むときは、移行（<see cref="Scene.SceneMigrator.MigrateReferences"/>。FR-EDT-09、D-ENG-59 (E)）の 1 段として呼ぶ。
/// <c>.meta</c> が無い（表に無い）パスと、すでに GUID の値は、そのまま残す。読み込みの置き換えなので、変更の通知も未保存の印も付けない。
/// </summary>
public static class PathReferenceMigration
{
    /// <summary>Texture の本体を指す fileID。ほかのアセット参照（FR-INS-07 の欄）と同じ形で、サブアセットでない普通のアセットの fileID。</summary>
    private const long LegacyTextureMainFileId = 2800000;

    public const long TextureMainFileId = Project.AssetDragData.MainAssetFileId;

    /// <summary>
    /// シーンの Volume の <c>profile</c>（型情報の上は文字列）のパスを、GUID の文字列（32 桁。<see cref="AssetGuid"/>）に替える。
    /// 戻り値は、替えた数。GUID からパスへは <see cref="AssetDatabase.ResolvePath"/> が引く。
    /// </summary>
    public static int MigrateVolumeProfileReferences(SceneDocument scene, AssetDatabase database)
    {
        ArgumentNullException.ThrowIfNull(scene);
        ArgumentNullException.ThrowIfNull(database);
        var count = 0;
        foreach (var entity in scene.Entities())
        {
            var volume = entity.FindComponent("Volume");
            if (volume?.Get("profile") is JsonValue value && value.TryGetValue<string>(out var path)
                && !string.IsNullOrWhiteSpace(path) && !AssetGuid.TryParse(path, out _)
                && database.TryGetGuid(path, out var guid))
            {
                volume.Set("profile", JsonValue.Create(guid.ToString()));
                count++;
            }
        }
        return count;
    }

    /// <summary>
    /// Profile の参照（<c>ref</c>）のパラメータ（Texture）のパスを、<c>{guid, fileID}</c> に替える。戻り値は、替えた数。
    /// </summary>
    public static int MigrateProfileReferences(VolumeProfileDocument document, AssetDatabase database)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(database);
        var count = 0;
        foreach (var component in document.Components.Where(component => component.IsKnown))
        {
            var schema = document.Schema.FindVolumeOverride(component.TypeName);
            foreach (var (name, parameter) in component.Parameters)
            {
                if (schema?.FindField(name) is { FieldType: "ref" } && NormalizeLegacyMainFileId(parameter.Value, database))
                {
                    count++;
                }
                else if (schema?.FindField(name) is { FieldType: "ref" }
                    && parameter.Value is JsonValue value && value.TryGetValue<string>(out var path)
                    && !string.IsNullOrWhiteSpace(path) && database.TryGetGuid(path, out var guid))
                {
                    parameter.Value = new JsonObject { ["guid"] = guid.ToString(), ["fileID"] = TextureMainFileId };
                    count++;
                }
            }
        }
        return count;
    }

    // 前の移行処理は、Texture の本体の fileID を 2800000（Unity の Texture2D の本体）で書いた。今の本体は 0。
    // GUID が今あるアセットを指し、そのアセットに fileID 2800000 のサブアセットが無い（単体の Texture）ときだけ 0 に直す。
    private static bool NormalizeLegacyMainFileId(JsonNode? value, AssetDatabase database)
    {
        if (value is not JsonObject reference || reference["fileID"] is not JsonValue id || !id.TryGetValue<long>(out var fileId)
            || fileId != LegacyTextureMainFileId
            || reference["guid"] is not JsonValue guidNode || !guidNode.TryGetValue<string>(out var guidText)
            || !AssetGuid.TryParse(guidText, out var guid) || !database.TryGetPath(guid, out var path)
            || database.GetSubAssets(path).Any(sub => sub.FileId == fileId))
        {
            return false;
        }
        reference["fileID"] = TextureMainFileId;
        return true;
    }
}
