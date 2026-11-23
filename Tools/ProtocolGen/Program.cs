using System.Text;
using SDEngine.Tools.ProtocolGen;

// 使い方: ProtocolGen <protocol.json> <schema.json> <出力フォルダ>
if (args.Length != 3)
{
    Console.Error.WriteLine("使い方: ProtocolGen <protocol.json> <schema.json> <出力フォルダ>");
    return 2;
}

try
{
    var protocol = ProtocolGenerator.Generate(File.ReadAllText(args[0]));
    var builtinAssets = BuiltinAssetsGenerator.Generate(File.ReadAllText(args[1]));
    Directory.CreateDirectory(args[2]);
    // BOM なしの UTF-8、改行は LF（.editorconfig）。テストはバイト列で比べる。
    var encoding = new UTF8Encoding(false);
    File.WriteAllText(Path.Combine(args[2], ProtocolGenerator.OutputFileName), protocol, encoding);
    File.WriteAllText(Path.Combine(args[2], BuiltinAssetsGenerator.OutputFileName), builtinAssets, encoding);
    return 0;
}
catch (Exception exception) when (exception is IOException or InvalidDataException or System.Text.Json.JsonException)
{
    Console.Error.WriteLine($"ProtocolGen に失敗した: {exception.Message}");
    return 1;
}
