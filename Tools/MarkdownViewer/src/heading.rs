//! 見出しの `id` と、ページ内の目次。

use std::collections::{HashMap, HashSet};

/// 題から作れる文字が無いときの `id`。
const FALLBACK_SLUG: &str = "section";

/// 目次の 1 項目。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TocItem {
    /// 見出しの段（2 か 3）。
    pub level: u8,
    /// 見出しの `id`。
    pub id: String,
    /// 見出しの題（文字だけ）。
    pub title: String,
    /// この `##` の下の `###`。
    pub children: Vec<TocItem>,
}

/// ページ内の目次。`##` を親、`###` を子にする。
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Toc {
    pub items: Vec<TocItem>,
}

impl Toc {
    /// 見出しを 1 つ足す。`##` と `###` のほかは入れない。
    /// `##` より前の `###` は最上位に置く。
    pub fn push(&mut self, level: u8, id: String, title: String) {
        let item = TocItem {
            level,
            id,
            title,
            children: Vec::new(),
        };
        match (level, self.items.last_mut()) {
            (2, _) => self.items.push(item),
            (3, Some(parent)) if parent.level == 2 => parent.children.push(item),
            (3, _) => self.items.push(item),
            _ => {}
        }
    }
}

/// 題から `id` の元を作る。英字は小文字にし、空白の並びは `-` 1 つにする。
/// 英数字（日本語を含む）、`-`、`_` のほかの記号は落とす。
pub fn slug(text: &str) -> String {
    let joined = text
        .split_whitespace()
        .map(|word| {
            word.chars()
                .filter(|c| c.is_alphanumeric() || *c == '-' || *c == '_')
                .flat_map(char::to_lowercase)
                .collect::<String>()
        })
        .filter(|word| !word.is_empty())
        .collect::<Vec<_>>()
        .join("-");
    if joined.is_empty() {
        FALLBACK_SLUG.to_string()
    } else {
        joined
    }
}

/// 1 つの文書の中で、`id` が重ならないように配る。
#[derive(Debug, Default)]
pub struct IdAllocator {
    used: HashSet<String>,
    next_suffix: HashMap<String, usize>,
}

impl IdAllocator {
    /// 題の `id` を返す。使った `id` なら `-1`、`-2` と足す。
    pub fn allocate(&mut self, title: &str) -> String {
        let base = slug(title);
        if self.used.insert(base.clone()) {
            return base;
        }
        let suffix = self.next_suffix.entry(base.clone()).or_insert(0);
        loop {
            *suffix += 1;
            let candidate = format!("{base}-{suffix}");
            if self.used.insert(candidate.clone()) {
                return candidate;
            }
        }
    }
}
