//! 公開するフォルダのファイルの一覧と、ファイルから URL を決める規則。

use std::collections::BTreeSet;
use std::io;
use std::path::Path;

/// フォルダの中のファイル（名前が `.` で始まるファイルとフォルダを除く）と、URL の先頭（`<base>`）。
#[derive(Debug, Clone)]
pub struct Site {
    /// URL の先頭。`/` で始まり `/` で終わる。
    base: String,
    /// フォルダからの相対パス（区切りは `/`）。
    files: BTreeSet<String>,
}

impl Site {
    /// `root` の下を読み、ファイルの一覧を作る。`base` は `--base-path` の値（前後の `/` は無くてもよい）。
    pub fn load(root: &Path, base: &str) -> io::Result<Site> {
        let mut files = BTreeSet::new();
        collect(root, "", &mut files)?;
        Ok(Site {
            base: normalize_base(base),
            files,
        })
    }

    /// URL の先頭（`/` で始まり `/` で終わる）。
    pub fn base(&self) -> &str {
        &self.base
    }

    /// フォルダからの相対パスの一覧（名前の順）。
    pub fn files(&self) -> impl Iterator<Item = &str> {
        self.files.iter().map(String::as_str)
    }

    /// 相対パスのファイルがあれば真。
    pub fn contains(&self, path: &str) -> bool {
        self.files.contains(path)
    }

    /// 相対パスのファイルの URL。
    pub fn url_of(&self, path: &str) -> String {
        url_of(&self.base, path)
    }
}

/// 相対パス（区切りは `/`）のファイルの URL を決める。
/// `index.md` はそのフォルダ、ほかの `.md` は拡張子を除いた名前のフォルダ、`.md` でないファイルはそのままのパス。
/// パスの文字はパーセントエンコードする。
pub fn url_of(base: &str, path: &str) -> String {
    let page = match path.strip_suffix(".md") {
        Some(stem) if stem == "index" || stem.ends_with("/index") => {
            &stem[..stem.len() - "index".len()]
        }
        Some(stem) => &format!("{stem}/"),
        None => path,
    };
    format!("{}{}", normalize_base(base), percent_encode(page))
}

/// `base` を `/` で始まり `/` で終わる形にする。
fn normalize_base(base: &str) -> String {
    let trimmed = base.trim_matches('/');
    if trimmed.is_empty() {
        "/".to_string()
    } else {
        format!("/{trimmed}/")
    }
}

/// URL のパスに使えない文字を `%XX` にする。英数字、`-._~`、区切りの `/` は残す。
pub fn percent_encode(path: &str) -> String {
    let mut out = String::with_capacity(path.len());
    for byte in path.bytes() {
        if byte.is_ascii_alphanumeric() || b"-._~/".contains(&byte) {
            out.push(byte as char);
        } else {
            out.push_str(&format!("%{byte:02X}"));
        }
    }
    out
}

/// `dir` の下のファイルを `prefix` を付けて `files` に足す。名前が `.` で始まるものは見ない。
fn collect(dir: &Path, prefix: &str, files: &mut BTreeSet<String>) -> io::Result<()> {
    for entry in std::fs::read_dir(dir)? {
        let entry = entry?;
        let name = entry.file_name().to_string_lossy().into_owned();
        if name.starts_with('.') {
            continue;
        }
        let path = format!("{prefix}{name}");
        if entry.file_type()?.is_dir() {
            collect(&entry.path(), &format!("{path}/"), files)?;
        } else {
            files.insert(path);
        }
    }
    Ok(())
}
