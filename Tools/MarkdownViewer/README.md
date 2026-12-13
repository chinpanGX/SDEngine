# MarkdownViewer

`work/` などの Markdown のフォルダを、手元のブラウザで見る（`serve`）か、静的な HTML に書き出す（`build`）道具。Rust で書く。Markdown から本文の HTML を作る変換は `src/render.rs` の `render` の 1 つだけで、`serve` と `build` はどちらもこれを呼ぶ。期待値は `tests/fixtures/` の `.md` と隣の `.html`（`cargo test render_golden`）。`build` は全ページを書き、`.md` でないファイルと同梱のファイル（`assets/vendor/` を `.viewer/vendor/` へ）を写す。出力先は、空か、前の `build` が置いた印のファイル `.markdown-viewer` がある所だけを使う。

## 導入

1. [rustup](https://rustup.rs/) で Rust を入れる（Arm64 の Windows では `rustup-init.exe` の aarch64 版）。
2. このフォルダで `cargo --version` を実行する。`rust-toolchain.toml` が版（1.100.0）と対象（`aarch64-pc-windows-msvc`）、`rustfmt` と `clippy` を決めているので、足りなければ rustup が自動で入れる。

`cargo` は必須の道具で、PATH に無いと `Tests\RunTests.bat` の L0 MarkdownViewer が FAIL になる。

## 実行

```
cargo run -- serve <フォルダ> [--port 3000]
cargo run -- build <フォルダ> [--output ./dist] [--base-path /]
```

ビルドの出力はリポジトリの `Build/markdown-viewer/` に置く（`.cargo/config.toml`）。

`main` に `docs/` か `Tools/MarkdownViewer/` の変更が入ると、`.github/workflows/docs.yml` が `build` で docs/ をサイトにし、GitHub Pages に出す。

## テスト

`Tests\RunTests.bat` が次を回す。手で回すときもこのフォルダで同じものを実行する。

| レベル | コマンド |
|---|---|
| L0 | `cargo build`、`cargo clippy --all-targets -- -D warnings`、`cargo fmt --check` |
| L1 | `cargo test` |
