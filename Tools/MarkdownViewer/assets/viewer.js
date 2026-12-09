// ページの枠の動き。テーマの保存、左右の欄の開け閉め、木の絞り込み、目次の今の位置の強調、
// コードの色付け、数式と Mermaid の図を描く。
(() => {
  const root = document.documentElement;
  const body = document.body;
  const themeKey = "markdown-viewer-theme";
  const narrow = window.matchMedia("(max-width: 960px)");
  const dark = window.matchMedia("(prefers-color-scheme: dark)");

  // テーマ: 選んだものをブラウザに保存する。選んでいなければ OS の設定に従う。
  const saved = localStorage.getItem(themeKey);
  if (saved === "light" || saved === "dark") {
    root.dataset.theme = saved;
  }
  const theme = () => root.dataset.theme || (dark.matches ? "dark" : "light");
  // コードの色付けの CSS は、今のテーマの方だけを効かせる。
  const applyCodeTheme = () => {
    const isDark = theme() === "dark";
    document.getElementById("hljs-light").disabled = isDark;
    document.getElementById("hljs-dark").disabled = !isDark;
  };
  applyCodeTheme();
  dark.addEventListener("change", applyCodeTheme);
  document.getElementById("theme-toggle").addEventListener("click", () => {
    const next = theme() === "dark" ? "light" : "dark";
    root.dataset.theme = next;
    localStorage.setItem(themeKey, next);
    applyCodeTheme();
  });

  // コードの色付け、数式、図。どれも同梱のファイルで、ブラウザの中で描く。
  // 図の色は開いたときのテーマで決まり、切り替えたあとは開き直すまで変わらない。
  if (window.hljs) {
    window.hljs.highlightAll();
  }
  if (window.katex) {
    for (const span of document.querySelectorAll("span.math")) {
      window.katex.render(span.textContent, span, {
        displayMode: span.classList.contains("math-display"),
        throwOnError: false,
      });
    }
  }
  if (window.mermaid) {
    window.mermaid.initialize({ startOnLoad: false, theme: theme() === "dark" ? "dark" : "default" });
    window.mermaid.run({ querySelector: "pre.mermaid" });
  }

  // 欄の開け閉め: 広いときは閉じる印、狭いときは開く印を切り替える。
  const toggle = (name) => {
    if (narrow.matches) {
      body.classList.toggle(name + "-open");
    } else {
      body.classList.toggle(name + "-closed");
    }
  };
  document.getElementById("toggle-tree").addEventListener("click", () => toggle("tree"));
  document.getElementById("toggle-toc").addEventListener("click", () => toggle("toc"));
  narrow.addEventListener("change", () => body.classList.remove("tree-open", "toc-open"));

  // 検索: ファイル名と題に、入れた文字を含む項目だけを残す。
  const search = document.getElementById("search");
  search.addEventListener("input", () => {
    const query = search.value.trim().toLowerCase();
    for (const item of document.querySelectorAll("#tree li.file")) {
      const text = (item.dataset.path + " " + item.textContent).toLowerCase();
      item.classList.toggle("hidden", query !== "" && !text.includes(query));
    }
    // 中に残った項目が無いフォルダを隠す。深いフォルダから順に見る。
    const folders = Array.from(document.querySelectorAll("#tree li.folder")).reverse();
    for (const folder of folders) {
      const visible = folder.querySelector("li.file:not(.hidden)") !== null;
      folder.classList.toggle("hidden", !visible);
      if (query !== "" && visible) {
        folder.querySelector("details").open = true;
      }
    }
  });

  // 目次: 画面の上の方にある見出しの項目を強調する。
  const links = new Map();
  for (const link of document.querySelectorAll("#toc a[href^='#']")) {
    const target = document.getElementById(decodeURIComponent(link.getAttribute("href").slice(1)));
    if (target) {
      links.set(target, link);
    }
  }
  if (links.size > 0 && "IntersectionObserver" in window) {
    const visible = new Set();
    const observer = new IntersectionObserver((entries) => {
      for (const entry of entries) {
        if (entry.isIntersecting) {
          visible.add(entry.target);
        } else {
          visible.delete(entry.target);
        }
      }
      const first = Array.from(links.keys()).find((heading) => visible.has(heading));
      if (first) {
        for (const link of links.values()) {
          link.classList.toggle("current", link === links.get(first));
        }
      }
    }, { rootMargin: "0px 0px -70% 0px" });
    for (const heading of links.keys()) {
      observer.observe(heading);
    }
  }
})();
