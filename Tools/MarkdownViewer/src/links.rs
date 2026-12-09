//! 本文の相対リンクと画像のパスを、指す先のファイルの URL に書き換える。

use crate::render::{Rendered, render_with};
use crate::site::Site;

/// 指す先のファイルが無いリンク。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BrokenLink {
    /// リンクを書いたファイル（フォルダからの相対パス）。
    pub source: String,
    /// リンクのある行（1 から数える）。
    pub line: usize,
    /// 本文に書いたままのリンク先。
    pub target: String,
}

/// `source`（フォルダからの相対パス）の本文 `md` を変換し、相対リンクと画像のパスを URL に書き換える。
/// スキーム付き、`/` で始まるもの、`#` だけのリンクは書き換えない。`#` より後ろはそのまま残す。
/// 指す先のファイルが一覧に無いリンクを、行の順に返す。
pub fn rewrite_links(site: &Site, source: &str, md: &str) -> (Rendered, Vec<BrokenLink>) {
    let mut broken = Vec::new();
    let rendered = render_with(md, &mut |url, offset| {
        if !is_relative(url) {
            return None;
        }
        let (path, fragment) = match url.find('#') {
            Some(at) => url.split_at(at),
            None => (url, ""),
        };
        match resolve(source, &percent_decode(path)) {
            Some(target) if site.contains(&target) => {
                Some(format!("{}{fragment}", site.url_of(&target)))
            }
            _ => {
                broken.push(BrokenLink {
                    source: source.to_string(),
                    line: md[..offset].matches('\n').count() + 1,
                    target: url.to_string(),
                });
                None
            }
        }
    });
    (rendered, broken)
}

/// スキームを持たず、`/` と `#` で始まらない、空でない URL なら真。
fn is_relative(url: &str) -> bool {
    let has_scheme = url
        .split_once(':')
        .is_some_and(|(scheme, _)| !scheme.contains(['/', '?', '#']));
    !(url.is_empty() || has_scheme || url.starts_with(['/', '#']))
}

/// `source` のあるフォルダから相対の `path` を、フォルダからの相対パスにする。フォルダの外に出れば `None`。
fn resolve(source: &str, path: &str) -> Option<String> {
    let mut parts: Vec<&str> = source.split('/').collect();
    parts.pop();
    for part in path.split('/') {
        match part {
            "" | "." => {}
            ".." => {
                parts.pop()?;
            }
            _ => parts.push(part),
        }
    }
    Some(parts.join("/"))
}

/// `%XX` を元のバイトに戻す。UTF-8 にならなければ元の文字列を返す。
fn percent_decode(text: &str) -> String {
    let bytes = text.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        let hex = bytes
            .get(i + 1..i + 3)
            .and_then(|h| std::str::from_utf8(h).ok());
        match (bytes[i], hex.and_then(|h| u8::from_str_radix(h, 16).ok())) {
            (b'%', Some(byte)) => {
                out.push(byte);
                i += 3;
            }
            (byte, _) => {
                out.push(byte);
                i += 1;
            }
        }
    }
    String::from_utf8(out).unwrap_or_else(|_| text.to_string())
}
