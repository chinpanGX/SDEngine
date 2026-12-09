//! コードの色付け、Mermaid、数式の要素と、ページの枠が外のサイトのファイルを読まないことを確かめる。

use std::fs;
use std::path::{Path, PathBuf};

use markdown_viewer::layout::{ASSET_URL_DIR, load_titles, page};
use markdown_viewer::render::render;
use markdown_viewer::site::Site;

#[test]
fn extras_mermaid_block_becomes_pre() {
    let html = render("```mermaid\ngraph TD\n  A-->B\n```\n").html;
    assert_eq!(
        html,
        "<pre class=\"mermaid\">graph TD\n  A--&gt;B\n</pre>\n"
    );
}

#[test]
fn extras_other_code_block_keeps_language_class() {
    let html = render("```rust\nfn main() {}\n```\n").html;
    assert_eq!(
        html,
        "<pre><code class=\"language-rust\">fn main() {}\n</code></pre>\n"
    );
}

#[test]
fn extras_inline_math_becomes_span() {
    let html = render("式 $a^2 + b^2$ です\n").html;
    assert_eq!(
        html,
        "<p>式 <span class=\"math math-inline\">a^2 + b^2</span> です</p>\n"
    );
}

#[test]
fn extras_display_math_becomes_span() {
    let html = render("$$\\sum_{i=1}^n i < n^2$$\n").html;
    assert_eq!(
        html,
        "<p><span class=\"math math-display\">\\sum_{i=1}^n i &lt; n^2</span></p>\n"
    );
}

#[test]
fn extras_single_dollar_stays_text() {
    let html = render("値段は $5 です\n").html;
    assert_eq!(html, "<p>値段は $5 です</p>\n");
}

/// `src="..."` か `href="..."` の値を、`tag` の要素ごとに集める。
fn attribute_values(html: &str, tag: &str, attribute: &str) -> Vec<String> {
    let open = format!("<{tag} ");
    let key = format!("{attribute}=\"");
    html.match_indices(&open)
        .filter_map(|(at, _)| {
            let element = &html[at..at + html[at..].find('>').unwrap()];
            let start = element.find(&key)? + key.len();
            let end = start + element[start..].find('"').unwrap();
            Some(element[start..end].to_string())
        })
        .collect()
}

fn sample_page() -> String {
    let root: PathBuf =
        std::env::temp_dir().join(format!("markdown-viewer-extras-{}", std::process::id()));
    let _ = fs::remove_dir_all(&root);
    fs::create_dir_all(&root).unwrap();
    fs::write(root.join("index.md"), "# 入口\n").unwrap();
    let site = Site::load(&root, "/docs/").unwrap();
    let titles = load_titles(&root, &site).unwrap();
    page(&site, &titles, "index.md", &render("# 入口\n"))
}

#[test]
fn extras_page_reads_only_bundled_files() {
    let html = sample_page();
    let scripts = attribute_values(&html, "script", "src");
    let links = attribute_values(&html, "link", "href");
    assert!(
        scripts.len() >= 3,
        "highlight.js、Mermaid、KaTeX の script が無い"
    );
    assert!(links.len() >= 2, "highlight.js と KaTeX の css が無い");
    let prefix = format!("/docs/{ASSET_URL_DIR}");
    let assets = Path::new(env!("CARGO_MANIFEST_DIR")).join("assets");
    for url in scripts.iter().chain(&links) {
        let lower = url.to_ascii_lowercase();
        assert!(
            !lower.starts_with("http:") && !lower.starts_with("https:"),
            "{url} は外のサイトを読む"
        );
        let file = url
            .strip_prefix(&prefix)
            .unwrap_or_else(|| panic!("{url} は同梱のファイルを指さない"));
        assert!(assets.join(file).is_file(), "{url} のファイルが無い");
    }
}
