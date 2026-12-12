using System.Text;
using SDEngine.Editor.Cli;

// JSON を UTF-8（BOM なし）で書く。
Console.OutputEncoding = new UTF8Encoding(false);
return CliApp.Run(args, Console.Out, Console.Error);
