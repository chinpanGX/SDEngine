//! ファイルの URL（`<base>` と §2.2 の表）、本文のリンクの書き換え、無い先へのリンクの一覧を確かめる。

use std::fs;
use std::path::PathBuf;

use markdown_viewer::links::{BrokenLink, rewrite_links};
use markdown_viewer::site::{Site, url_of};

/// テストごとの一時フォルダに、`(相対パス, 中身)` のファイルを書く。
fn make_site(name: &str, files: &[(&str, &str)]) -> PathBuf {
    let root = std::env::temp_dir().join(format!(
        "markdown-viewer-links-{}-{name}",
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

fn sample(name: &str) -> PathBuf {
    make_site(
        name,
        &[
            ("index.md", "# 入口\n"),
            ("guides/index.md", "# ガイド\n"),
            ("guides/development.md", "# 開発\n\n## 準備\n"),
            ("images/a.png", "png"),
            ("ガイド/はじめに.md", "# はじめに\n"),
            (".git/config", "x"),
            (".hidden.md", "x"),
            ("guides/.draft.md", "x"),
        ],
    )
}

#[test]
fn links_url_of_follows_table() {
    assert_eq!(url_of("/", "index.md"), "/");
    assert_eq!(url_of("/", "guides/index.md"), "/guides/");
    assert_eq!(url_of("/", "guides/development.md"), "/guides/development/");
    assert_eq!(url_of("/", "images/a.png"), "/images/a.png");
    assert_eq!(url_of("/sdengine/", "index.md"), "/sdengine/");
    assert_eq!(
        url_of("/sdengine/", "guides/development.md"),
        "/sdengine/guides/development/"
    );
    assert_eq!(
        url_of("/sdengine/", "images/a.png"),
        "/sdengine/images/a.png"
    );
}

#[test]
fn links_url_of_percent_encodes_japanese() {
    assert_eq!(
        url_of("/", "ガイド/はじめに.md"),
        "/%E3%82%AC%E3%82%A4%E3%83%89/%E3%81%AF%E3%81%98%E3%82%81%E3%81%AB/"
    );
    assert_eq!(url_of("/", "images/a b.png"), "/images/a%20b.png");
}

#[test]
fn links_site_lists_files_without_dot_names() {
    let site = Site::load(&sample("list"), "/").unwrap();
    let files: Vec<&str> = site.files().collect();
    assert_eq!(
        files,
        [
            "guides/development.md",
            "guides/index.md",
            "images/a.png",
            "index.md",
            "ガイド/はじめに.md"
        ]
    );
    assert_eq!(site.url_of("guides/index.md"), "/guides/");
}

#[test]
fn links_rewrite_relative_md_and_image() {
    let site = Site::load(&sample("rewrite"), "/").unwrap();
    let md = "[開発](development.md) [入口](../index.md) [準備](development.md#準備) \
              ![図](../images/a.png) [外](https://example.com/a.md) [内](#上)\n";
    let (rendered, broken) = rewrite_links(&site, "guides/index.md", md);
    let html = rendered.html;
    assert!(broken.is_empty(), "{broken:?}");
    assert!(html.contains("href=\"/guides/development/\""), "{html}");
    assert!(html.contains("href=\"/\""), "{html}");
    assert!(
        html.contains("href=\"/guides/development/#%E6%BA%96%E5%82%99\"")
            || html.contains("href=\"/guides/development/#準備\""),
        "{html}"
    );
    assert!(html.contains("src=\"/images/a.png\""), "{html}");
    assert!(html.contains("href=\"https://example.com/a.md\""), "{html}");
    assert!(
        html.contains("href=\"#%E4%B8%8A\"") || html.contains("href=\"#上\""),
        "{html}"
    );
}

#[test]
fn links_rewrite_uses_base_path() {
    let site = Site::load(&sample("base"), "/sdengine/").unwrap();
    let md = "[入口](index.md) [開発](guides/development.md#準備) ![図](images/a.png) [日本語](ガイド/はじめに.md)\n";
    let (rendered, broken) = rewrite_links(&site, "index.md", md);
    let html = rendered.html;
    assert!(broken.is_empty(), "{broken:?}");
    assert!(html.contains("href=\"/sdengine/\""), "{html}");
    assert!(
        html.contains("href=\"/sdengine/guides/development/#"),
        "{html}"
    );
    assert!(html.contains("src=\"/sdengine/images/a.png\""), "{html}");
    assert!(
        html.contains(
            "href=\"/sdengine/%E3%82%AC%E3%82%A4%E3%83%89/%E3%81%AF%E3%81%98%E3%82%81%E3%81%AB/\""
        ),
        "{html}"
    );
}

#[test]
fn links_broken_links_have_source_and_line() {
    let site = Site::load(&sample("broken"), "/").unwrap();
    let md = "# 開発\n\n[ある](index.md)\n\n[無い](missing.md#a) と\n![無い図](../images/b.png)\n\n[外](../../outside.md) [隠し](.draft.md)\n";
    let (_, broken) = rewrite_links(&site, "guides/development.md", md);
    let at = |line: usize, target: &str| BrokenLink {
        source: "guides/development.md".to_string(),
        line,
        target: target.to_string(),
    };
    assert_eq!(
        broken,
        [
            at(5, "missing.md#a"),
            at(6, "../images/b.png"),
            at(8, "../../outside.md"),
            at(8, ".draft.md"),
        ]
    );
}
