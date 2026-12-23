#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Bunaudio (bunashimezy)
"""
The user manual as an A5 PDF.

  manual/manual.md       the manual, exported as Markdown from the Claude Doc
                         "MINUET DAP PICO 取扱説明書" (pictures become
                         "*Image: <alt>*" lines in the export)
  manual/images/*.png    the screen pictures (manual/screens/make_screens.cpp)
  manual/render_pdf.js   HTML -> PDF (Playwright / Chromium)

  python3 manual/build_pdf.py [--md manual/manual.md] [--out dist/...pdf]

Two passes: the PDF is made once, the pages of the chapters are read from it
(pdftotext), and it is made again with the page numbers in the contents.
"""
import argparse
import datetime
import html
import os
import re
import subprocess
import sys

import markdown

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# alt text of a picture in the doc (its start) -> file in manual/images
IMAGES = [
    ("保存しました", "s_saved.png"),
    ("停止中に保存", "s_later.png"),
    ("ホーム画面", "s_home.png"),
    ("クイックメニュー", "s_qm.png"),
    ("音質の画面", "s_eq.png"),
    ("DAC設定", "s_dac.png"),
    ("System画面（表示）", "s_sys1.png"),
    ("System画面（音声）", "s_sys2.png"),
    ("アップサンプリング 非対応", "s_sys3.png"),
]

CSS = r"""
@page { size: A5; margin: 13mm 11mm 14mm 11mm; }
* { box-sizing: border-box; }
html { font-family: "Noto Sans CJK JP", "IPAGothic", sans-serif; font-size: 8.4pt;
       line-height: 1.62; color: #1d2327; -webkit-print-color-adjust: exact; }
body { margin: 0; }
:root { --accent: #12937e; --accent-light: #e5f4f1; --line: #d3dcdc; --sub: #5d6a6c; }

/* cover */
.cover { height: 210mm; width: 148mm; padding: 0 16mm; display: flex; flex-direction: column;
         justify-content: center; page-break-after: always; position: relative;
         background: linear-gradient(160deg, #0e2a2b 0%, #123c3a 55%, #12937e 140%); color: #fff; }
.cover .brand { position: absolute; top: 14mm; left: 16mm; height: 9mm; }
.cover .brand-old {
                color: #9fdccf; }
.cover h1 { font-size: 26pt; line-height: 1.15; margin: 0; letter-spacing: .02em; font-weight: 700; }
.cover .sub { font-size: 13pt; margin-top: 3mm; color: #cfeee7; letter-spacing: .3em; }
.cover .bar { width: 22mm; height: 1.2mm; background: #3ad1b4; margin: 8mm 0 6mm; border-radius: 1mm; }
.cover .meta { font-size: 8.5pt; color: #cfe3e0; line-height: 1.9; }
.cover .foot { position: absolute; bottom: 14mm; left: 16mm; right: 16mm; font-size: 7pt; color: #8fb5ae;
               border-top: .2mm solid #2f5f5a; padding-top: 3mm; }

/* contents */
.toc { page-break-after: always; }
.toc h2 { border: none; margin-top: 0; }
.toc ol { list-style: none; padding: 0; margin: 0; }
.toc li.c { display: flex; align-items: baseline; font-size: 9pt; font-weight: 700; margin-top: 2.6mm; }
.toc li.s { display: flex; align-items: baseline; font-size: 7.8pt; color: var(--sub); padding-left: 6mm;
            margin-top: .6mm; }
.toc .n { color: var(--accent); width: 6mm; flex: none; }
.toc li.s .n { width: 8mm; font-weight: 400; }
.toc .dots { flex: 1; border-bottom: .2mm dotted #b9c4c4; margin: 0 1.5mm; transform: translateY(-.8mm); }
.toc .p { font-variant-numeric: tabular-nums; min-width: 5mm; text-align: right; }

/* chapters */
h2 { font-size: 13pt; margin: 0 0 4mm; padding: 0 0 2mm; border-bottom: .5mm solid var(--accent);
     page-break-before: always; display: flex; align-items: baseline; gap: 2.5mm; }
h2 .num { color: var(--accent); font-size: 15pt; font-weight: 700; }
h3 { font-size: 9.6pt; margin: 5.5mm 0 2mm; padding-left: 2.2mm; border-left: 1.1mm solid var(--accent);
     line-height: 1.35; page-break-after: avoid; }
h3 .num { color: var(--accent); margin-right: 1.5mm; font-weight: 700; }
p { margin: 0 0 2.2mm; text-align: justify; }
ul, ol { margin: 0 0 2.4mm; padding-left: 5mm; }
li { margin: .4mm 0; }
li::marker { color: var(--accent); }
strong { color: #0f3b37; }
code { font-family: "Noto Sans Mono CJK JP", monospace; font-size: 7.6pt; background: #eef2f2;
       padding: 0 .8mm; border-radius: .6mm; }
table { width: 100%; border-collapse: collapse; margin: 1mm 0 3.2mm; font-size: 7.5pt; line-height: 1.42;
        page-break-inside: auto; }
tr { page-break-inside: avoid; }
th { background: var(--accent); color: #fff; font-weight: 700; text-align: left; padding: 1.2mm 1.6mm; }
td { padding: .9mm 1.6mm; border-bottom: .2mm solid var(--line); vertical-align: top; }
tr:nth-child(even) td { background: #f4f8f7; }
td:first-child { font-weight: 500; min-width: 16mm; }

/* pictures of the screen */
.figs { display: flex; flex-wrap: wrap; gap: 4mm; margin: 2mm 0 3.5mm; page-break-inside: avoid; }
figure { margin: 0; width: 38mm; break-inside: avoid; }
figure img { width: 38mm; height: 38mm; display: block; border-radius: 1.6mm; border: .3mm solid #2b3436; }
figcaption { font-size: 6.6pt; color: var(--sub); margin-top: 1.2mm; line-height: 1.4; }

.note { background: var(--accent-light); border-left: 1mm solid var(--accent); padding: 1.8mm 2.4mm;
        border-radius: 0 1mm 1mm 0; margin: 2mm 0 3mm; }
.note p:last-child { margin-bottom: 0; }
"""


def slug_images(md_text):
    """'*Image: alt*' lines -> HTML figures; neighbours go side by side."""
    lines = md_text.split("\n")
    out, group = [], []

    def flush():
        if group:
            figs = "".join(group)
            out.append('<div class="figs">' + figs + "</div>")
            out.append("")
            group.clear()

    for ln in lines:
        m = re.match(r"^\*Image: (.*)\*\s*$", ln.strip())
        if m:
            alt = m.group(1)
            fname = next((f for key, f in IMAGES if alt.startswith(key)), None)
            if fname is None:
                print("no picture for:", alt, file=sys.stderr)
                continue
            src = "file://" + os.path.join(HERE, "images", fname)
            group.append('<figure><img src="%s" alt="%s"><figcaption>%s</figcaption></figure>'
                         % (src, html.escape(alt), html.escape(alt)))
            continue
        if group and ln.strip() == "":
            continue  # blank lines between pictures keep them together
        flush()
        out.append(ln)
    flush()
    return "\n".join(out)


def build_html(md_text, pages=None):
    lines = md_text.split("\n")
    title = "MINUET DAP PICO 取扱説明書"
    if lines and lines[0].startswith("# "):
        title = lines[0][2:].strip()
        lines = lines[1:]
    # the byline of the doc (date · author) is replaced by the cover
    while lines and (lines[0].strip() == "" or re.match(r"^[A-Z][a-z]{2} \d{1,2}, \d{4}", lines[0].strip())):
        lines = lines[1:]
    body_md = slug_images("\n".join(lines))
    # notes that start with **注意**
    body_md = re.sub(r"^\*\*注意\*\*：(.*)$", r'<div class="note" markdown="1">**注意**：\1</div>', body_md, flags=re.M)
    body = markdown.markdown(body_md, extensions=["tables", "sane_lists", "md_in_html"])

    # chapter / section numbers, and the contents
    toc, ch, sec = [], 0, 0

    def h2(m):
        nonlocal ch, sec
        ch += 1
        sec = 0
        text = m.group(2)
        toc.append(("c", "%d" % ch, text))
        return '<h2 id="c%d"><span class="num">%d</span>%s</h2>' % (ch, ch, text)

    def h3(m):
        nonlocal sec
        sec += 1
        text = m.group(2)
        toc.append(("s", "%d.%d" % (ch, sec), text))
        return '<h3 id="c%d-%d"><span class="num">%d.%d</span>%s</h3>' % (ch, sec, ch, sec, text)

    # one pass, in document order (the sections take the number of their chapter)
    body = re.sub(r"<h([23])>(.*?)</h\1>",
                  lambda m: h2(m) if m.group(1) == "2" else h3(m), body)

    toc_html = ['<section class="toc"><h2>目次</h2><ol>']
    for kind, num, text in toc:
        plain = re.sub(r"<[^>]+>", "", text)
        p = (pages or {}).get(num, "")
        toc_html.append('<li class="%s"><span class="n">%s</span><span>%s</span><span class="dots"></span>'
                        '<span class="p">%s</span></li>' % (kind, num, plain, p))
    toc_html.append("</ol></section>")

    ver = re.search(r"v(\d+\.\d+\.\d+)", md_text)
    today = datetime.date.today()
    logo = "file://" + os.path.join(HERE, "images", "bunaudio_logo_white.png")
    cover = ('<section class="cover"><img class="brand" src="%s" alt="Bunaudio">' % logo +
             '<h1>MINUET<br>DAP PICO</h1><div class="sub">取扱説明書</div><div class="bar"></div>'
             '<div class="meta">ファームウェア %s<br>%d年%d月%d日 版</div>'
             '<div class="foot">MINUET DAP PICO / PPDZ標準 / PPDZ Model B 対応</div></section>'
             % ("v" + ver.group(1) if ver else "", today.year, today.month, today.day))
    head = '<!DOCTYPE html><html lang="ja"><head><meta charset="utf-8"><title>%s</title><style>%s</style></head>' % (
        html.escape(title), CSS)
    # the cover is a PDF of its own (no page number on it), put in front later
    cover_doc = head + '<style>@page { margin: 0; }</style><body>%s</body></html>' % cover
    return head + "<body>%s%s</body></html>" % ("".join(toc_html), body), toc, cover_doc


def render(html_path, pdf_path, footer=True):
    cmd = ["node", os.path.join(HERE, "render_pdf.js"), html_path, pdf_path]
    if not footer:
        cmd.append("--no-footer")
    subprocess.run(cmd, check=True)


def chapter_pages(pdf_path, toc):
    """page of each chapter / section heading, read from the PDF text"""
    out = subprocess.run(["pdftotext", "-layout", pdf_path, "-"], capture_output=True, text=True, check=True).stdout
    pages = out.split("\f")
    found, start = {}, 1  # after the contents
    for kind, num, text in toc:
        plain = re.sub(r"<[^>]+>", "", text)
        key = re.sub(r"\s+", "", num + plain)
        for i in range(start, len(pages)):
            if key in re.sub(r"\s+", "", pages[i]):
                found[num] = str(i + 1)
                start = i
                break
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--md", default=os.path.join(HERE, "manual.md"))
    ap.add_argument("--out", default=os.path.join(ROOT, "dist", "MINUET_DAP_PICO_manual_A5.pdf"))
    a = ap.parse_args()
    with open(a.md, encoding="utf-8") as f:
        md_text = f.read()
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    html_path = os.path.splitext(a.out)[0] + ".html"

    body_pdf = os.path.splitext(a.out)[0] + ".body.pdf"
    cover_html = os.path.splitext(a.out)[0] + ".cover.html"
    cover_pdf = os.path.splitext(a.out)[0] + ".cover.pdf"
    doc, toc, cover = build_html(md_text)
    with open(html_path, "w", encoding="utf-8") as f:
        f.write(doc)
    render(html_path, body_pdf)
    pages = chapter_pages(body_pdf, toc)
    doc, _, cover = build_html(md_text, pages)
    with open(html_path, "w", encoding="utf-8") as f:
        f.write(doc)
    render(html_path, body_pdf)
    with open(cover_html, "w", encoding="utf-8") as f:
        f.write(cover)
    render(cover_html, cover_pdf, footer=False)
    subprocess.run(["pdfunite", cover_pdf, body_pdf, a.out], check=True)
    for tmp in (body_pdf, cover_pdf, cover_html, html_path):
        os.remove(tmp)
    missing = [n for _, n, _ in toc if n not in pages]
    print("pdf:", a.out, "| headings without a page:", missing or "none")


if __name__ == "__main__":
    main()
