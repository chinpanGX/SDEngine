//! ページの枠（木、検索の欄、目次、テーマの切り替え、欄の開け閉め）と、木の一覧を確かめる。

use std::fs;
use std::path::PathBuf;

use markdown_viewer::layout::{load_titles, page, title_of};
use markdown_viewer::links::rewrite_links;
use markdown_viewer::site::Site;

/// テストごとの一時フォルダに、`(相対パス, 中身)` のファイルを書く。
fn make_site(name: &str, files: &[(&str, &str)]) -> PathBuf {
    let root = std::env::temp_dir().join(format!(
        "markdown-viewer-layout-{}-{name}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&root);
    for (path, text) in files {
        let path = root.join(path);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, text).unwrap();
    }
    root
}

const DEVELOPMENT: &str = "# 開発\n\n## 準備\n\n### 道具\n\n## 手順\n";

/// fixture のフォルダから、`guides/development.md` のページを作る。
fn sample_page(name: &str) -> String {
    let root = make_site(
        name,
        &[
            ("index.md", "# 入口\n"),
            ("guides/index.md", "# ガイド\n"),
            ("guides/development.md", DEVELOPMENT),
            ("guides/notitle.md", "本文だけ\n"),
            ("images/a.png", "png"),
            ("ガイド/はじめに.md", "# はじめに & 終わり\n"),
            (".git/config", "x"),
            (".hidden.md", "x"),
            ("guides/.draft.md", "x"),
        ],
    );
    let site = Site::load(&root, "/docs/").unwrap();
    let titles = load_titles(&root, &site).unwrap();
    let (rendered, _) = rewrite_links(&site, "guides/development.md", DEVELOPMENT);
    page(&site, &titles, "guides/development.md", &rendered)
}

#[test]
fn layout_page_has_frame_elements() {
    let html = sample_page("frame");
    for needle in [
        "id=\"tree\"",
        "id=\"search\"",
        "id=\"toc\"",
        "id=\"theme-toggle\"",
        "id=\"toggle-tree\"",
        "id=\"toggle-toc\"",
        "<main",
    ] {
        assert!(html.contains(needle), "{needle} が無い");
    }
    assert!(html.starts_with("<!DOCTYPE html>"));
    assert!(html.contains("<title>開発</title>"));
    assert!(html.contains("max-width: 960px"));
    assert!(html.contains("localStorage"));
    assert!(html.contains("prefers-color-scheme"));
}

#[test]
fn layout_tree_lists_every_md() {
    let html = sample_page("tree");
    for (url, title) in [
        ("/docs/", "入口"),
        ("/docs/guides/", "ガイド"),
        ("/docs/guides/development/", "開発"),
        ("/docs/guides/notitle/", "notitle.md"),
        (
            "/docs/%E3%82%AC%E3%82%A4%E3%83%89/%E3%81%AF%E3%81%98%E3%82%81%E3%81%AB/",
            "はじめに &amp; 終わり",
        ),
    ] {
        let link = format!("href=\"{url}\"");
        assert!(html.contains(&link), "{url} が木に無い");
        assert!(html.contains(title), "{title} が木に無い");
    }
    assert_eq!(html.matches("data-path=").count(), 5);
    assert!(!html.contains("a.png"));
    assert!(!html.contains(".hidden.md"));
    assert!(!html.contains(".draft.md"));
    assert!(html.contains("aria-current=\"page\""));
}

#[test]
fn layout_toc_lists_headings() {
    let html = sample_page("toc");
    for id in ["準備", "道具", "手順"] {
        assert!(
            html.contains(&format!("href=\"#{id}\"")),
            "{id} が目次に無い"
        );
    }
}

#[test]
fn layout_title_of_uses_first_h1_or_file_name() {
    assert_eq!(title_of("a/b.md", "前置き\n# 題 #\n# 次\n"), "題");
    assert_eq!(title_of("a/b.md", "```\n# コード\n```\n"), "b.md");
    assert_eq!(title_of("a/b.md", "## 小見出し\n"), "b.md");
}
