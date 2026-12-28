# MCP サーバー

SDEngine の MCP サーバー（`Editor.Mcp.exe`）は、AI の道具（Claude Code など）からシーンやアセットを操作するためのものです。`Editor.Cli` の命令を、1 つずつ MCP のツールとして出します。`editor_open` はエディタを起動します。ほかのツールは、エディタを起動しません。動いているエディタには命令を送りません。エディタで同じシーンを開いているときは、エディタで開き直してください。

## ビルドする

リポジトリのフォルダーで次を実行します。`Editor.Mcp.exe` は、`Build/bin/Debug/` にできます。

```powershell
pwsh -NoProfile -File Tools/sd.ps1 build -Project Editor.Mcp
pwsh -NoProfile -File Tools/sd.ps1 build -Project Runtime
pwsh -NoProfile -File Tools/sd.ps1 build -Project Editor
```

次の 5 つのツールは、`Editor.Mcp.exe` と同じフォルダーの `Runtime.exe` を使います。そのため、`Runtime` もビルドしてください。

- `scene_render`: シーンを描画します。
- `script_build`: スクリプトのあるプロジェクトでは、ビルドの最後に、`Runtime.exe` がスクリプトの型情報（`schema.json`）を書きます。
- `test_edit` と `test_play`: スクリプトのテストを実行します。テストの書き方は、[スクリプトのテスト](スクリプトのテスト.md) にあります。
- `build_player`: `Runtime.exe` と、`Runtime.exe` が読むファイル（`SDEngine.dll`、`Shaders/`）を、配るゲームの一式に写します。無ければ失敗します。

`editor_open` のツールは、`Editor.Mcp.exe` と同じフォルダーの `Editor.exe` を使います。そのため、`Editor` もビルドしてください。

## Claude Code に登録する

### リポジトリで使うとき

リポジトリの根に `.mcp.json` があります。Claude Code でリポジトリのフォルダーを開くと、`sdengine` の MCP サーバーが見つかります。初めて開いたときは、Claude Code がこのサーバーを使ってよいかを尋ねます。許可してください。

```json
{
  "mcpServers": {
    "sdengine": {
      "command": "Build/bin/Debug/Editor.Mcp.exe",
      "args": ["--project", "Samples/Demo"]
    }
  }
}
```

`--project` は、`Assets/` のあるフォルダーです。リポジトリでは、デモのプロジェクトの `Samples/Demo` です。`Assets/` が無いと、サーバーは起動しません。

サーバーが見つからないときは、絶対パスで手で登録します。リポジトリのフォルダーで次を実行します。

```powershell
claude mcp add sdengine -- "$PWD\Build\bin\Debug\Editor.Mcp.exe" --project "$PWD\Samples\Demo"
```

### 配る一式を使うとき

配る一式（`SDEngine-Editor-<ハッシュ>/`）には、`Editor.Mcp.exe` と `Runtime.exe` が入っています。ゲームのプロジェクトのフォルダーで次を実行します。`<一式>` は、配る一式を置いたフォルダーです。

```powershell
claude mcp add sdengine -- "<一式>\Editor.Mcp.exe" --project "$PWD"
```

## ツールの名前

ツールの名前は `<グループ>_<動詞>` です。`Editor.Cli` の命令 `<グループ> <動詞>` に当たります。動詞の `-` は `_` にします。グループの無い命令（シーンの操作）は、グループを `scene` にします。

| Editor.Cli の命令 | MCP のツール |
|---|---|
| `render` | `scene_render` |
| `add-component` | `scene_add_component` |
| `prefab create` | `prefab_create` |
| `asset create` | `asset_create` |
| `asset rename` | `asset_rename` |
| `editor open` | `editor_open` |
| `build player` | `build_player` |
| `buildscene list` | `buildscene_list` |
| `buildscene add` | `buildscene_add` |
| `buildscene remove` | `buildscene_remove` |
| `buildscene move` | `buildscene_move` |
| `buildscene enable` | `buildscene_enable` |
| `projectsettings create` | `projectsettings_create` |
| `projectsettings list` | `projectsettings_list` |
| `projectsettings set` | `projectsettings_set` |
| `test edit` | `test_edit` |
| `test play` | `test_play` |

ツールの引数は、命令の引数とオプションと同じです。ただし、名前に `|` や `[` がある引数は、AI のクライアントが受け付けないので、次の名前にします。元の書き方は、その引数の説明に入ります。

| ツール | 命令での書き方 | ツールの引数の名前 |
|---|---|---|
| `asset_create` | `scene\|volume\|material\|component\|system` | `kind` |
| `scene_reparent` | `parent-id\|root` | `parent` |
| `scene_set_field` | `type.field[.index]` | `field` |
| `volume_active`、`volume_override` | `true\|false` | `value` |

すべてのツールに `out` があります。`out` を指定すると、元のファイルを変えずに、結果をそのファイルに書きます。`build_player` の `out` は、ゲームの一式を作る先のフォルダーで、必須です。命令の一覧と説明は、`Editor.Cli.exe help` で確かめられます。

## 書き出すシーンの一覧を編集する

`buildscene_*` は、`Assets/Settings/EditorBuildSettings.asset` を編集します。引数の `row` は、オフの行も数えた 0 からの行の番号です。結果の `buildIndex` は、オンの行だけに付く 0 からの番号で、ゲームがシーンを番号で開くときに使います。オフの行の `buildIndex` は `null` です。

## スクリプトの雛形を作る

`asset_create` の種類に `component` か `system` を渡すと、C++ のスクリプトの雛形ができます。この 2 種類では、`name` が必須です。

同じ名前の `.h` か `.cpp` がフォルダーにあると、失敗します。名前に番号を足して作ることはしません。

渡した `name` は、`asset_create` が C++ の識別子に直します。例えば、`Player Health` は `PlayerHealth` になります。使える文字が 1 つも無いときは、`NewComponent` か `NewSystem` の名前で作ります。作った名前は、結果の `path` で分かります。

`component` の結果の `path` と `guid` は、`.h` のものです。`.cpp` は、同じフォルダーに同じ名前でできます。`system` では `.cpp` だけができ、`path` と `guid` も `.cpp` のものです。

## エディタを開く

`editor_open` は、`Editor.exe` を起動します。エディタの終わりを待たずに、`started` と `pid` を返します。`started` は、起動したかどうかです。`pid` は、エディタのプロセスの ID です。

同じパスの `Editor.exe` が動いていれば、起動しません。このときは、`started` が偽になり、`pid` は動いているエディタのものになります。

`Editor.exe` が開くプロジェクトは、`Editor.exe` のフォルダーから上へ `SDEngine.slnx` を探したフォルダーの下の `Samples/Demo` です。そのフォルダーとサーバーの `--project` が違うと、失敗します。エディタが動いていても、失敗します。

配る一式を `SDEngine.slnx` の無い場所に置くと、失敗します。

`out` は、結果に影響しません。

## ゲームをビルドする

`build_player` は、配るゲームの一式をフォルダーに作ります。引数は次の 2 つです。`out` は必須で、`scene` は省けます。

| 引数 | 内容 |
|---|---|
| `scene` | 最初に開くシーン。`Assets/` の中のファイルを指定します。省くと、書き出すシーンの一覧の、オンの行の一番上のシーンから始まります |
| `out` | 一式を作る先のフォルダー。無いフォルダーか、空のフォルダーを指定します |

書き出すシーンの一覧は、`Assets/Settings/EditorBuildSettings.asset` です。`buildscene_add` などで変えられます。一覧があるときは、次の場合に失敗し、フォルダーを作りません。

- `scene` のシーンが、一覧にオンで入っていない。
- オンの行が 1 つも無い。
- オンの行のシーンのファイルが無い。`Assets/` の外か、`Assets/VisualTests/` の中にある場合も同じです。

一覧が無いプロジェクトで `scene` を省いても、失敗します。

初めに、`script_build` と同じビルドをします。ビルドエラーがあると、`ok` が偽になり、フォルダーを作りません。エラーは、結果の `build` に入ります。

空でないフォルダーには作りません。プロジェクトの `Assets/` の中にも作りません。どちらも失敗になり、フォルダーの中身は変わりません。

できた一式の `Runtime.exe` を引数なしで起動すると、最初のシーンからゲームが始まります。スクリプトの `LoadScene` で切り替えられるのは、一式を作ったときに一覧でオンだったシーンです。

## render の画像

`scene_render` は、シーンをヘッドレスで描画して PNG に書きます。`out` に PNG のパスを指定します（必須）。`resolution`（既定は `1280x720`）と `frames`（既定は `1`）も指定できます。

結果には、テキストの JSON と、描いた PNG の画像の 2 つが入ります。AI の道具は、画像を見て描画を確かめられます。PNG を読めなかったときは、テキストの結果だけを返します。
