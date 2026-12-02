#!/usr/bin/env python3
"""Doc-render leak check — scan the GENERATED Doxygen HTML for un-rendered Markdown.

Run AFTER `make docs`. Catches the class where an inline code/emphasis span fails
to render and leaks into the page as visible text — two symptoms of the same
Doxygen markdown bug (an inline `code` span sitting inside an ASCII "..." quote):

  1. literal escaped tags:  &lt;tt&gt;left&lt;/tt&gt;   (shows "<tt>left</tt>")
  2. raw backtick spans:    "read from bank `$00`"      (backticks shown verbatim)

A correctly-rendered code span becomes <span class="tt">…</span> with NO angle-tag
text and NO backticks, so any of the above in prose is a real defect.

It also follows every relative link of the built site (href and src): the file
must exist and, for an HTML target, so must the #anchor. `make docs-strict` does
not see those: Doxygen passes a raw link to a missing page through silently.

Pure stdlib. A source-side regex can't reliably detect this (a `code` span BETWEEN
two quotes is indistinguishable from one INSIDE a quote), so we check the rendered
output instead — zero false positives. Skips `*_source.html` (verbatim code
listings) and Doxygen code fragments.
"""
from __future__ import annotations

import html
import re
import sys
from pathlib import Path
from urllib.parse import unquote

HTML_DIR = Path(__file__).resolve().parent.parent / "docs" / "build" / "html"

LITERAL_TAG = re.compile(r"&lt;/?(?:tt|em|b|i|strong|code|sub|sup|br)&gt;")
# A raw backtick code-span sitting inside a "..." quote, in prose (not a fragment).
QUOTE_CODE = re.compile(r'"[^"<]*`[^`<]+`[^"<]*"')

LINK = re.compile(r'<(?:a|area|img|script|link|source|iframe)\b[^>]*?\s(?:href|src)=(["\'])(.*?)\1',
                  re.S | re.I)
ANCHOR = re.compile(r'\s(?:id|name)=(["\'])(.*?)\1')
# Comments and inline script bodies hold strings that look like links.
NOT_MARKUP = re.compile(r'<!--.*?-->|(?<=<script)([^>]*>).*?(?=</script>)', re.S)
SCHEME = re.compile(r'[a-zA-Z][\w+.-]*:|//')
# Doxygen's own letter bar on its member indexes points at anchors and pages it
# does not write (seen with 1.18.0). No source of ours can fix it.
GENERATOR_LINK = re.compile(r'(?:(?:functions|globals)\w*\.html)?#index_\w+')
GENERATOR_PAGE = re.compile(r'(?:functions|globals)\w*\.html')
# docs/header.html sources these for the pinned Doxygen 1.16.1; 1.18.0 writes
# neither. Excused only on a page that a later Doxygen generated.
OLD_SCRIPTS = {"jquery.js", "dynsections.js"}
GENERATOR = re.compile(r'<meta name="generator" content="Doxygen (\d+)\.(\d+)')


def dead_links(root: Path) -> list[str]:
    root = root.resolve()
    anchors: dict[Path, set[str]] = {}

    def anchors_of(page: Path) -> set[str]:
        if page not in anchors:
            text = page.read_text(errors="replace")
            anchors[page] = {html.unescape(m[1]) for m in ANCHOR.findall(text)}
        return anchors[page]

    dead = []
    for f in sorted(root.rglob("*.html")):
        text = NOT_MARKUP.sub(lambda m: m[1] or "", f.read_text(errors="replace"))
        made_by = GENERATOR.search(text)
        newer = bool(made_by) and (int(made_by[1]), int(made_by[2])) >= (1, 18)
        for _, raw in LINK.findall(text):
            url = html.unescape(raw)
            if not url or SCHEME.match(url):
                continue
            if GENERATOR_PAGE.fullmatch(f.name) and GENERATOR_LINK.fullmatch(url):
                continue
            path, _, fragment = url.partition("#")
            path = unquote(path.partition("?")[0])
            target = (f.parent / path).resolve() if path else f
            where = f.relative_to(root)
            if not target.exists() and newer and target.name in OLD_SCRIPTS:
                continue
            if not target.exists():
                dead.append(f"{where}: dead link {url} — no such file in the site")
            elif fragment and target.suffix == ".html" and unquote(fragment) not in anchors_of(target):
                dead.append(f"{where}: dead link {url} — no such anchor")
    return dead


def main() -> int:
    if not HTML_DIR.is_dir():
        print(f"doc-render: {HTML_DIR} not found — run `make docs` first (skipping).")
        return 0
    findings: list[str] = []
    for f in sorted(HTML_DIR.glob("*.html")):
        if f.name.endswith("_source.html"):
            continue  # source-code listings legitimately contain backticks/brackets
        for lineno, line in enumerate(f.read_text(errors="replace").splitlines(), 1):
            if "class=\"fragment\"" in line or "<pre" in line:
                continue  # code blocks
            if LITERAL_TAG.search(line):
                findings.append(f"{f.name}:{lineno}: literal inline-format tag — "
                                "un-rendered Markdown (inline code/emphasis inside a \"...\" quote?)")
            if QUOTE_CODE.search(line):
                findings.append(f"{f.name}:{lineno}: raw backtick code-span in prose — "
                                "`code` inside a \"...\" quote; move the code outside the quotes")
    for x in findings:
        print(x)
    if findings:
        print(f"\ndoc-render: {len(findings)} leak(s) — see "
              "the 'code spans inside \"...\"' note in CONTRIBUTING / doc_consistency.")
    dead = dead_links(HTML_DIR)
    for x in dead:
        print(x)
    if dead:
        print(f"\ndoc-render: {len(dead)} dead relative link(s) in the built site.")
    if findings or dead:
        return 1
    print("doc-render: OK (no un-rendered Markdown, no dead relative link in the generated HTML).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
