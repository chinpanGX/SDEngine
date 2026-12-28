using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

/// <summary>会社名、製品名、版のファイル（YAML）が読めない。</summary>
public sealed class ProjectSettingsException : Exception
{
    public ProjectSettingsException(string message, int line = 0)
        : base(line > 0 ? $"{line} 行目: {message}" : message)
    {
        Line = line;
    }

    /// <summary>1 始まり。ファイルの行に結び付かないときは 0。</summary>
    public int Line { get; }
}

/// <summary>
/// 会社名、製品名、版（<c>ProjectSettings.asset</c>）の YAML の読み書き。外枠は Unity の ProjectSettings.asset と同じ。
/// ランタイム側の LoadProjectSettings（Asset）が同じファイルを読む。無い項目、読めない値の決まりは、C++ と同じにする
/// （違うと、エディタの表示と Runtime の動きが違うため）。空の製品名は、プロジェクトの根を知らないので、空のまま持つ。
/// </summary>
public static class ProjectSettingsSerializer
{
    public const string FileName = "ProjectSettings.asset";

    public const string TopKey = "PlayerSettings";

    private const int ClassId = 129;

    private static readonly string[] KnownKeys = ["m_ObjectHideFlags", "companyName", "productName", "bundleVersion"];

    public static string Write(ProjectSettingsDocument document)
    {
        var settings = document.Settings;
        return SettingsAssetYaml.Write(ClassId, TopKey,
            [
                new("m_ObjectHideFlags", YamlNode.Scalar("0")),
                new("companyName", YamlNode.Scalar(settings.CompanyName)),
                new("productName", YamlNode.Scalar(settings.ProductName)),
                new("bundleVersion", YamlNode.Scalar(settings.Version)),
            ],
            document.Extras, document.KeyOrder);
    }

    /// <exception cref="ProjectSettingsException">ファイルの形が違う、値が読めないとき。</exception>
    public static ProjectSettingsDocument ReadFile(string path)
    {
        return Read(File.ReadAllText(path), path);
    }

    /// <exception cref="ProjectSettingsException">ファイルの形が違う、値が読めないとき。</exception>
    public static ProjectSettingsDocument Read(string yaml, string? path = null)
    {
        var source = SettingsAssetYaml.Read(yaml, TopKey, Error);
        var defaults = ProjectSettings.Default;
        var document = new ProjectSettingsDocument(path, new ProjectSettings
        {
            CompanyName = ReadText("companyName") ?? defaults.CompanyName,
            ProductName = ReadText("productName") ?? defaults.ProductName,
            Version = ReadText("bundleVersion") ?? defaults.Version,
        });
        SettingsAssetYaml.KeepKeys(source.Body, KnownKeys, document.Extras, document.KeyOrder);
        return document;

        string? ReadText(string key) => SettingsAssetYaml.ReadText(source.Body, key, source.Line, Error);
    }

    /// <summary>会社名、製品名、版のファイルなら読む。別の種類の <c>.asset</c> なら null。</summary>
    /// <exception cref="ProjectSettingsException">この種類のファイルだが、値が読めないとき。</exception>
    public static ProjectSettingsDocument? TryReadFile(string path)
    {
        var yaml = File.ReadAllText(path);
        return SettingsAssetYaml.HasTopKey(yaml, TopKey) ? Read(yaml, path) : null;
    }

    private static ProjectSettingsException Error(string message, int line)
    {
        return new ProjectSettingsException(message, line);
    }
}
