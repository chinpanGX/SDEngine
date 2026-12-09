//! ページの枠。左にフォルダの木と検索の欄、中に本文、右にページ内の目次を置き、
//! テーマの切り替えと左右の欄の開け閉めのボタンを付ける。枠の CSS と JS はページに埋め込み、
//! コードの色付け、Mermaid、KaTeX は同梱のファイル（`assets/vendor/`）を `ASSET_URL_DIR` から読む。

use std::collections::BTreeMap;
use std::fs;
use std::io;
use std::path::Path;

use pulldown_cmark::{Event, HeadingLevel, Parser, Tag, TagEnd};

use crate::heading::TocItem;
use crate::render::Rendered;
use crate::site::Site;

/// 枠の見た目（3 欄、ライトとダーク、狭いとき）。
const VIEWER_CSS: &str = include_str!("../assets/viewer.css");
/// テーマの保存、欄の開け閉め、木の絞り込み、目次の今の位置の強調。
const VIEWER_JS: &str = include_str!("../assets/viewer.js");

/// 同梱のファイル（`assets/` の中）を指す URL の、`base` から下のフォルダ。
/// 名前が `.` で始まるので、サイトの Markdown のフォルダとぶつからない。
pub const ASSET_URL_DIR: &str = ".viewer/";

/// ページの題。最初の `#` 見出しの文字、無ければファイル名。
pub fn title_of(path: &str, md: &str) -> String {
    let mut in_h1 = false;
    let mut title = String::new();
    for event in Parser::new(md) {
        match event {
            Event::Start(Tag::Heading {
                level: HeadingLevel::H1,
                ..
            }) => in_h1 = true,
            Event::End(TagEnd::Heading(HeadingLevel::H1)) => {
                if !title.trim().is_empty() {
                    return title.trim().to_string();
                }
                in_h1 = false;
            }
            Event::Text(text) | Event::Code(text) if in_h1 => title.push_str(&text),
            _ => {}
        }
    }
    file_name(path).to_string()
}

/// サイトのすべての `.md` を読み、相対パスから題への表を作る。
pub fn load_titles(root: &Path, site: &Site) -> io::Result<BTreeMap<String, String>> {
    let mut titles = BTreeMap::new();
    for path in site.files().filter(|path| path.ends_with(".md")) {
        let md = fs::read_to_string(root.join(path))?;
        titles.insert(path.to_string(), title_of(path, &md));
    }
    Ok(titles)
}

/// 本文と目次を枠の HTML に入れる。`titles` は `load_titles` の表、`current` は今のページの相対パス。
pub fn page(
    site: &Site,
    titles: &BTreeMap<String, String>,
    current: &str,
    rendered: &Rendered,
) -> String {
    let title = titles
        .get(current)
        .cloned()
        .unwrap_or_else(|| file_name(current).to_string());
    let mut root = Folder::default();
    for path in site.files().filter(|path| path.ends_with(".md")) {
        root.insert(path, path);
    }
    let mut tree = String::new();
    root.write(&mut tree, site, titles, current);
    let mut toc = String::new();
    write_toc(&mut toc, &rendered.toc.items);
    format!(
        r#"<!DOCTYPE html>
<html lang="ja">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<link rel="stylesheet" id="hljs-light" href="{assets}vendor/highlight/github.min.css">
<link rel="stylesheet" id="hljs-dark" href="{assets}vendor/highlight/github-dark.min.css">
<link rel="stylesheet" href="{assets}vendor/katex/katex.min.css">
<style>
{VIEWER_CSS}</style>
</head>
<body>
<header class="bar">
<button type="button" id="toggle-tree" aria-controls="sidebar" aria-label="フォルダの木を開け閉めする">☰</button>
<span class="bar-title">{title}</span>
<button type="button" id="theme-toggle" aria-label="ライトとダークを切り替える">◐</button>
<button type="button" id="toggle-toc" aria-controls="toc" aria-label="目次を開け閉めする">≡</button>
</header>
<nav id="sidebar" aria-label="フォルダの木">
<input type="search" id="search" placeholder="ファイル名と題で探す" aria-label="ファイル名と題で探す">
<ul id="tree">
{tree}</ul>
</nav>
<main id="content">
{body}</main>
<nav id="toc" aria-label="目次">
<ul>
{toc}</ul>
</nav>
<script src="{assets}vendor/highlight/highlight.min.js"></script>
<script src="{assets}vendor/katex/katex.min.js"></script>
<script src="{assets}vendor/mermaid/mermaid.min.js"></script>
<script>
{VIEWER_JS}</script>
</body>
</html>
"#,
        title = escape(&title),
        body = rendered.html,
        assets = format!("{}{ASSET_URL_DIR}", site.base()),
    )
}

/// 木の 1 つのフォルダ。ファイルは相対パス、子のフォルダは名前で並べる。
#[derive(Default)]
struct Folder<'a> {
    files: Vec<&'a str>,
    folders: BTreeMap<&'a str, Folder<'a>>,
}

impl<'a> Folder<'a> {
    /// `rest` はこのフォルダからのパス、`path` はサイトからの相対パス。
    fn insert(&mut self, rest: &'a str, path: &'a str) {
        match rest.split_once('/') {
            Some((name, rest)) => self.folders.entry(name).or_default().insert(rest, path),
            None => self.files.push(path),
        }
    }

    /// `index.md` を先に、ほかのファイル、子のフォルダの順に書く。
    fn write(
        &self,
        out: &mut String,
        site: &Site,
        titles: &BTreeMap<String, String>,
        current: &str,
    ) {
        let (index, others): (Vec<&str>, Vec<&str>) = self
            .files
            .iter()
            .partition(|path| file_name(path) == "index.md");
        for path in index.into_iter().chain(others) {
            let title = titles
                .get(path)
                .map(String::as_str)
                .unwrap_or_else(|| file_name(path));
            let mark = if path == current {
                " aria-current=\"page\""
            } else {
                ""
            };
            out.push_str(&format!(
                "<li class=\"file\" data-path=\"{path}\"><a href=\"{url}\"{mark}>{title}</a></li>\n",
                path = escape(path),
                url = escape(&site.url_of(path)),
                title = escape(title),
            ));
        }
        for (name, folder) in &self.folders {
            out.push_str(&format!(
                "<li class=\"folder\"><details open><summary>{}</summary><ul>\n",
                escape(name)
            ));
            folder.write(out, site, titles, current);
            out.push_str("</ul></details></li>\n");
        }
    }
}

/// 目次の項目を入れ子の `li` で書く。
fn write_toc(out: &mut String, items: &[TocItem]) {
    for item in items {
        out.push_str(&format!(
            "<li><a href=\"#{}\">{}</a>",
            escape(&item.id),
            escape(&item.title)
        ));
        if !item.children.is_empty() {
            out.push_str("<ul>\n");
            write_toc(out, &item.children);
            out.push_str("</ul>");
        }
        out.push_str("</li>\n");
    }
}

/// 相対パスの最後の名前。
fn file_name(path: &str) -> &str {
    path.rsplit('/').next().unwrap_or(path)
}

/// HTML の文字と属性の値に使えるように、`& < > " '` を置き換える。
fn escape(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for c in text.chars() {
        match c {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            '\'' => out.push_str("&#39;"),
            _ => out.push(c),
        }
    }
    out
}
