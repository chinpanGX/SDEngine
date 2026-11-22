using System.Text;
using SDEngine.Tools.ProtocolGen;

// 使い方: ProtocolGen <protocol.json> <出力フォルダ>
if (args.Length != 2)
{
    Console.Error.WriteLine("使い方: ProtocolGen <protocol.json> <出力フォルダ>");
    return 2;
}

try
{
    var generated = ProtocolGenerator.Generate(File.ReadAllText(args[0]));
    Directory.CreateDirectory(args[1]);
    // BOM なしの UTF-8、改行は LF（.editorconfig）。テストはバイト列で比べる。
    File.WriteAllText(Path.Combine(args[1], ProtocolGenerator.OutputFileName), generated, new UTF8Encoding(false));
    return 0;
}
catch (Exception exception) when (exception is IOException or InvalidDataException or System.Text.Json.JsonException)
{
    Console.Error.WriteLine($"ProtocolGen に失敗した: {exception.Message}");
    return 1;
}
