# /// script
# requires-python = ">=3.10"
# dependencies = ["markdown-it-py>=3,<5", "mdit-py-plugins>=0.4,<1", "latex2mathml>=3.77,<4", "playwright>=1.52,<2", "pypdf>=5.5,<8"]
# ///
"""从同名 Markdown 生成两份客户手册。运行 uv run tools/build_manual_pdfs.py。"""

import argparse
import base64
import html
import io
import mimetypes
import os
from pathlib import Path
import shutil
import tempfile
from urllib.parse import quote, unquote, urlsplit

from latex2mathml.converter import convert
from markdown_it import MarkdownIt
from mdit_py_plugins.dollarmath import dollarmath_plugin
from playwright.sync_api import sync_playwright
from pypdf import PdfReader, PdfWriter
from pypdf.generic import ArrayObject, DictionaryObject, NameObject, NumberObject, TextStringObject


TOOLS = Path(__file__).resolve().parent
DOCS = TOOLS.parent / "docs"
MANUALS = ("MxSim_Motion_操作手册", "MxSim_Motion_设计手册")
# 通过占位地址在输出 PDF 中识别外部附件，再写回与发布目录一致的相对路径。
ASSET_PREFIX = "https://manual-attachment.invalid/"


def render_html(source, stylesheet):
    parser = MarkdownIt("commonmark", {"html": True}).enable(["table", "strikethrough"])
    parser.use(dollarmath_plugin, renderer=lambda tex, opts: convert(
        tex, display="block" if opts["display_mode"] else "inline"))
    tokens = parser.parse(source.read_text(encoding="utf-8-sig"))
    for block in tokens:
        if block.type == "fence" and block.info.strip() == "mermaid":
            raise ValueError(f"{source.name} 需为 Mermaid 图配置可打印的矢量插图")
        for item in block.children or []:
            if item.type not in ("image", "link_open"):
                continue
            key = "src" if item.type == "image" else "href"
            url = urlsplit(item.attrGet(key))
            if url.scheme or url.netloc or not url.path:
                continue
            relative = unquote(url.path)
            path = (source.parent / relative).resolve()
            if not path.is_file():
                raise FileNotFoundError(path)
            if item.type == "image":
                mime = mimetypes.guess_type(path.name)[0]
                encoded = base64.b64encode(path.read_bytes()).decode("ascii")
                item.attrSet(key, f"data:{mime};base64,{encoded}")
            else:
                if path.suffix == ".md":
                    if path.stem not in MANUALS:
                        raise ValueError(f"缺少 PDF 配套文档：{relative}")
                    relative = str(Path(relative).with_suffix(".pdf")).replace(os.sep, "/")
                item.attrSet(key, ASSET_PREFIX + quote(relative) + ("#" + url.fragment if url.fragment else ""))
    body = parser.renderer.render(tokens, parser.options, {})
    title = next(tokens[i+1].content for i, token in enumerate(tokens)
                 if token.type == "heading_open" and token.tag == "h1")
    return (f'<!DOCTYPE html><html lang="zh-CN"><head><meta charset="utf-8">'
            f'<title>{html.escape(title)}</title><style>{stylesheet}</style></head>'
            f'<body>{body}</body></html>')


PREPARE_LAYOUT = r"""() => {
    // 将 Markdown 显式锚点附在标题上，防止分页后链接指向上一页页尾。
    for (const a of document.querySelectorAll('a[id]:not([href])')) {
        const parent = a.parentNode;
        const block = parent.tagName === 'P' && !parent.textContent.trim() ? parent : a;
        let next = block.nextElementSibling;
        while (next && !next.textContent.trim()) next = next.nextElementSibling;
        if (next && /^H[1-6]$/.test(next.tagName)) {
            next.prepend(a);
            if (block !== a && !block.children.length) block.remove();
        }
    }
    for (const h of document.querySelectorAll('h1,h2,h3,h4')) {
        if (!h.id) h.id = h.textContent.trim().toLowerCase().replace(/[^\p{L}\p{N}_\s-]/gu,'').replace(/\s+/g,'-');
        if (h.textContent.trim() === '目录') {
            let el = h.nextElementSibling;
            while (el && (el.tagName === 'OL' || el.tagName === 'UL')) {
                el.classList.add('contents');
                for (const a of el.querySelectorAll('a[href^="#"]')) {
                    const pageNumber = document.createElement('span');
                    pageNumber.className = 'folio'; pageNumber.textContent = '00'; a.append(pageNumber);
                }
                el = el.nextElementSibling;
            }
        }
    }
    for (const img of document.querySelectorAll('p > img:only-child')) {
        const p = img.parentElement, following = p.nextElementSibling;
        const fig = document.createElement('figure'); p.replaceWith(fig); fig.append(img);
        if (following?.tagName === 'P' && /^图\s*[\d一二三四五六七八九十]/.test(following.textContent.trim())) {
            const caption = document.createElement('figcaption');
            caption.append(...following.childNodes); fig.append(caption); following.remove();
        }
    }
    for (const a of document.querySelectorAll('a[href^="#"]')) {
        const id = decodeURIComponent(a.hash.slice(1));
        if (!document.getElementById(id)) throw new Error('无效章节链接：#'+id);
    }
}"""


def print_manual(page, source, folder, css):
    src = folder / (source.stem + ".html")
    src.write_text(render_html(source, css), encoding="utf-8")
    page.goto(src.as_uri())
    page.evaluate(PREPARE_LAYOUT)
    page.evaluate("async () => {await document.fonts.ready; await Promise.all([...document.images].map(i => i.decode()));}")
    font = "font:8px 'Microsoft YaHei',sans-serif;color:#455d68;"
    running_title = "MxSim.Motion　/　" + source.stem.split("_")[-1]
    header = f'<div style="margin:0 16mm;width:100%;{font}">{running_title}</div>'
    footer = (f'<div style="margin:0 16mm;width:100%;text-align:right;{font}">'
              '<span class="pageNumber"></span> / <span class="totalPages"></span></div>')
    def pdf_bytes():
        return page.pdf(format="A4", display_header_footer=True, header_template=header,
                        footer_template=footer, print_background=True, outline=True, tagged=True,
                        margin={"top":"17mm", "bottom":"16mm", "left":"16mm", "right":"16mm"})
    output = pdf_bytes()
    toc = page.locator(".contents a:has(.folio)")
    if toc.count():
        reader = PdfReader(io.BytesIO(output))
        numbers = {key.lstrip("/"): reader.get_destination_page_number(dest)+1
                   for key, dest in reader.named_destinations.items()}
        toc.evaluate_all("""(links, pages) => links.forEach(a => {
            const id = decodeURIComponent(a.hash.slice(1));
            if (!pages[id]) throw new Error('目录页码缺失：'+id);
            a.querySelector('.folio').textContent=pages[id];
        })""", numbers)
        output = pdf_bytes()
        final = PdfReader(io.BytesIO(output))
        for key, dest in final.named_destinations.items():
            key = key.lstrip("/")
            if key in numbers and final.get_destination_page_number(dest)+1 != numbers[key]:
                raise ValueError(f"目录页码在排版后发生变化：{key}")
    return PdfReader(io.BytesIO(output))


def package_links(reader, books, destination):
    writer = PdfWriter(clone_from=reader)
    for page in writer.pages:
        for ref in page.get("/Annots", []):
            link = ref.get_object()
            action = link.get("/A", {})
            uri = str(action.get("/URI", ""))
            if not uri.startswith(ASSET_PREFIX):
                if uri.startswith("file:"):
                    raise ValueError(f"PDF 中含本机路径：{uri}")
                continue
            asset = urlsplit(uri[len(ASSET_PREFIX):])
            name = unquote(asset.path)
            if name in books:
                remote = books[name]
                location = ArrayObject([NumberObject(0), NameObject("/Fit")])
                if asset.fragment:
                    destinations = {key.lstrip("/"): dest for key, dest in remote.named_destinations.items()}
                    target = destinations[unquote(asset.fragment)]
                    location = ArrayObject([NumberObject(remote.get_destination_page_number(target)),
                                            *target.dest_array[1:]])
                link[NameObject("/A")] = DictionaryObject({
                    NameObject("/S"): NameObject("/GoToR"), NameObject("/F"): TextStringObject(name),
                    NameObject("/D"): location})
            else:
                action[NameObject("/URI")] = TextStringObject(asset.path)
    writer.write(destination)


def find_browser():
    for cmd in ("msedge", "google-chrome", "chromium", "chromium-browser"):
        if exe := shutil.which(cmd):
            return exe
    for env, path in (("ProgramFiles(x86)", "Microsoft/Edge/Application/msedge.exe"),
                      ("ProgramFiles", "Google/Chrome/Application/chrome.exe")):
        candidate = Path(os.environ.get(env, "")) / path
        if candidate.is_file():
            return str(candidate)
    return None


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--browser", help="可选，指定已安装的 Chromium、Edge 或 Chrome")
    cli.add_argument("--output", type=Path, default=DOCS, help="输出目录，默认为 docs")
    args = cli.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    css = (TOOLS / "manual-print.css").read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(dir=args.output) as tmp:
        folder = Path(tmp).resolve()
        books = {}
        with sync_playwright() as runtime:
            browser = runtime.chromium.launch(executable_path=args.browser or find_browser(), headless=True)
            page = browser.new_page()
            page.emulate_media(media="print")
            for name in MANUALS:
                books[name+".pdf"] = print_manual(page, DOCS/(name+".md"), folder, css)
            browser.close()
        for name, reader in books.items():
            package_links(reader, books, folder/name)
        for name, reader in books.items():
            os.replace(folder/name, args.output/name)
            print(f"{name}  {len(reader.pages)} 页")


if __name__ == "__main__":
    main()
