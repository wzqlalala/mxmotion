# /// script
# requires-python = ">=3.10"
# dependencies = ["markdown-it-py>=3,<5", "mdit-py-plugins>=0.4,<1", "latex2mathml>=3.77,<4", "playwright>=1.52,<2", "pypdf>=5.5,<8"]
# ///
"""从同名 Markdown 生成两份客户手册（匹配迈曦软件 V3.0 文档模板与纯黑排版样式）。
运行方式：uv run tools/build_manual_pdfs.py
"""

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
BRAND = DOCS / "images" / "brand"
MANUALS = ("MxSim_Motion_操作手册", "MxSim_Motion_设计手册")
# 通过占位地址在输出 PDF 中识别外部附件，再写回与发布目录一致的相对路径。
ASSET_PREFIX = "https://manual-attachment.invalid/"

MANUAL_META = {
    "MxSim_Motion_操作手册": {
        "brand_en": "MxSim.Motion",
        "product_cn": "多体动力学仿真软件",
        "doc_badge": "用户使用指南",
        "header_title": "MxSim.Motion 用户使用指南",
        "tagline": "让工程师拥有驾驭复杂世界的数字工具",
    },
    "MxSim_Motion_设计手册": {
        "brand_en": "MxSim.Motion",
        "product_cn": "多体动力学仿真软件",
        "doc_badge": "技术设计手册",
        "header_title": "MxSim.Motion 技术设计手册",
        "tagline": "让工程师拥有驾驭复杂世界的数字工具",
    },
}


def img_data_uri(path: Path) -> str:
    if not path.is_file():
        raise FileNotFoundError(f"缺少品牌素材文件：{path}")
    mime = mimetypes.guess_type(path.name)[0] or "image/png"
    encoded = base64.b64encode(path.read_bytes()).decode("ascii")
    return f"data:{mime};base64,{encoded}"


def render_cover_html(stem: str) -> str:
    meta = MANUAL_META[stem]
    logo_uri = img_data_uri(BRAND / "maixi-logo.png")
    qr_uri = img_data_uri(BRAND / "maixi-qr.png")
    hero_uri = img_data_uri(BRAND / "motion-cover-hero.png")

    # 透视网格 SVG，复刻迈曦官方用户使用指南封面的底部浅蓝透视底纹
    grid_lines = []
    # 水平线（透视间距由疏到密）
    y_rows = [18, 25, 34, 45, 58, 74, 93, 115, 140, 168, 198]
    for y in y_rows:
        grid_lines.append(f'<line x1="0" y1="{y}" x2="1000" y2="{y}" stroke="#C9D8E6" stroke-width="1"/>')
    # 放射透视线（收敛于视平线中心 (500, -140)）
    vx, vy = 500.0, -140.0
    for bx in range(-420, 1460, 72):
        # 计算与 y=18 的交点
        t = (18.0 - vy) / (198.0 - vy)
        tx = vx + (bx - vx) * t
        grid_lines.append(f'<line x1="{tx:.1f}" y1="18" x2="{bx:.1f}" y2="198" stroke="#C9D8E6" stroke-width="1"/>')
    grid_svg = (
        '<svg viewBox="0 0 1000 202" preserveAspectRatio="none" '
        'style="position:absolute;left:0;right:0;bottom:0;width:100%;height:56mm;z-index:1;">'
        '<defs><linearGradient id="fadeTop" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#FFFFFF" stop-opacity="1"/>'
        '<stop offset="28%" stop-color="#FFFFFF" stop-opacity="0"/>'
        '</linearGradient></defs>'
        + "".join(grid_lines)
        + '<line x1="0" y1="198" x2="1000" y2="198" stroke="#9EB7CE" stroke-width="1.4"/>'
        + '<rect x="0" y="0" width="1000" height="72" fill="url(#fadeTop)"/>'
        + "</svg>"
    )

    return f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<style>
  @page {{ size: A4; margin: 0; }}
  * {{ box-sizing: border-box; margin: 0; padding: 0; }}
  html, body {{
    width: 210mm;
    height: 297mm;
    background: #FFFFFF;
    overflow: hidden;
    -webkit-print-color-adjust: exact;
    print-color-adjust: exact;
  }}
  .cover {{
    position: relative;
    width: 210mm;
    height: 297mm;
    background: #FFFFFF;
  }}
  .top-logo {{
    position: absolute;
    top: 13mm;
    left: 16mm;
    height: 16.5mm;
    width: auto;
    display: block;
  }}
  .title-block {{
    position: absolute;
    top: 52mm;
    left: 16.5mm;
    border-left: 2.6pt solid #1F51B5;
    padding: 0.5mm 0 1.2mm 7mm;
  }}
  .brand-en {{
    font-family: "Segoe UI", "Microsoft YaHei", Arial, sans-serif;
    font-size: 36pt;
    font-weight: 600;
    color: #1F51B5;
    line-height: 1.12;
    letter-spacing: 0.4pt;
  }}
  .product-cn {{
    margin-top: 3.5mm;
    font-family: "SimHei", "Microsoft YaHei", sans-serif;
    font-size: 32pt;
    font-weight: 700;
    color: #000000;
    line-height: 1.18;
    letter-spacing: 1.2pt;
  }}
  .doc-badge {{
    display: inline-block;
    margin-top: 5.5mm;
    padding: 2mm 6.5mm;
    background: #1F51B5;
    color: #FFFFFF;
    font-family: "SimHei", "Microsoft YaHei", sans-serif;
    font-size: 21pt;
    font-weight: 700;
    line-height: 1.25;
    letter-spacing: 1.5pt;
  }}
  .tagline {{
    margin-top: 5.5mm;
    font-family: "Microsoft YaHei", "SimHei", sans-serif;
    font-size: 12pt;
    font-weight: 400;
    color: #7A828C;
    letter-spacing: 0.5pt;
  }}
  .hero-stage {{
    position: absolute;
    top: 136mm;
    left: 0;
    right: 0;
    height: 118mm;
    display: flex;
    align-items: center;
    justify-content: center;
  }}
  .hero-img {{
    position: relative;
    z-index: 2;
    width: 162mm;
    max-height: 106mm;
    object-fit: contain;
    mix-blend-mode: multiply;
    margin-bottom: 6mm;
  }}
  .cover-footer {{
    position: absolute;
    left: 16.5mm;
    right: 16.5mm;
    bottom: 10mm;
    display: flex;
    align-items: flex-end;
    justify-content: space-between;
  }}
  .company-info {{
    font-family: "Microsoft YaHei", "SimSun", sans-serif;
    color: #333333;
    line-height: 1.6;
  }}
  .company-cn {{
    font-size: 10.5pt;
    color: #222222;
  }}
  .company-en {{
    font-family: "Arial", "Times New Roman", sans-serif;
    font-size: 9.5pt;
    color: #444444;
  }}
  .qr-box {{
    width: 24.5mm;
    height: 24.5mm;
    padding: 1.2mm;
    background: #F4F4F4;
    border: 0.4pt solid #E2E2E2;
  }}
  .qr-box img {{
    width: 100%;
    height: 100%;
    display: block;
  }}
</style>
</head>
<body>
  <div class="cover">
    <img class="top-logo" src="{logo_uri}" alt="迈曦软件" />
    <div class="title-block">
      <div class="brand-en">{html.escape(meta["brand_en"])}</div>
      <div class="product-cn">{html.escape(meta["product_cn"])}</div>
      <div class="doc-badge">{html.escape(meta["doc_badge"])}</div>
      <div class="tagline">{html.escape(meta["tagline"])}</div>
    </div>
    <div class="hero-stage">
      {grid_svg}
      <img class="hero-img" src="{hero_uri}" alt="MxSim.Motion 多体动力学仿真" />
    </div>
    <div class="cover-footer">
      <div class="company-info">
        <div class="company-cn">湖南迈曦软件有限责任公司</div>
        <div class="company-en">Hunan Maixi software Co., LTD</div>
      </div>
      <div class="qr-box">
        <img src="{qr_uri}" alt="迈曦软件公众号二维码" />
      </div>
    </div>
  </div>
</body>
</html>"""


def render_html(source: Path, stylesheet: str) -> str:
    parser = MarkdownIt("commonmark", {"html": True}).enable(["table", "strikethrough"])
    parser.use(
        dollarmath_plugin,
        renderer=lambda tex, opts: convert(tex, display="block" if opts["display_mode"] else "inline"),
    )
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
    title = next(
        tokens[i + 1].content
        for i, token in enumerate(tokens)
        if token.type == "heading_open" and token.tag == "h1"
    )
    return (
        f'<!DOCTYPE html><html lang="zh-CN"><head><meta charset="utf-8">'
        f"<title>{html.escape(title)}</title><style>{stylesheet}</style></head>"
        f"<body>{body}</body></html>"
    )


PREPARE_LAYOUT = r"""() => {
    // 封面已展示主标题，隐藏文档首位 H1 避免正文首页重复
    const firstH1 = document.querySelector('body > h1');
    if (firstH1) firstH1.classList.add('cover-hidden');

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

    // 首个可见 H2 不强制换页（避免正文首页空白）
    const firstH2 = document.querySelector('h2');
    if (firstH2) {
        firstH2.classList.add('no-page-break');
        if (firstH2.textContent.trim() === '文件修订历史') {
            const tbl = firstH2.nextElementSibling;
            if (tbl && tbl.tagName === 'TABLE') tbl.classList.add('revision-table');
        }
    }

    for (const h of document.querySelectorAll('h1,h2,h3,h4,h5')) {
        if (!h.id) {
            h.id = h.textContent.trim().toLowerCase()
                .replace(/[^\p{L}\p{N}_\s-]/gu, '')
                .replace(/\s+/g, '-');
        }
        if (h.textContent.trim() === '目录') {
            let el = h.nextElementSibling;
            while (el && (el.tagName === 'OL' || el.tagName === 'UL')) {
                el.classList.add('contents');
                for (const a of el.querySelectorAll('a[href^="#"]')) {
                    const label = document.createElement('span');
                    label.className = 'toc-title';
                    label.append(...a.childNodes);
                    const dots = document.createElement('span');
                    dots.className = 'toc-dots';
                    const pageNumber = document.createElement('span');
                    pageNumber.className = 'folio';
                    pageNumber.textContent = '00';
                    a.append(label, dots, pageNumber);
                }
                el = el.nextElementSibling;
            }
        }
    }

    // 识别图注并封装为 figure
    for (const img of document.querySelectorAll('p > img:only-child')) {
        const p = img.parentElement, following = p.nextElementSibling;
        const fig = document.createElement('figure');
        p.replaceWith(fig);
        fig.append(img);
        if (following?.tagName === 'P' && /^图\s*[\d一二三四五六七八九十]/.test(following.textContent.trim())) {
            const caption = document.createElement('figcaption');
            caption.append(...following.childNodes);
            fig.append(caption);
            following.remove();
        }
    }

    // 识别表标题段落（“表 X-Y ...”或“表 X.Y ...”）并居中加粗
    for (const p of document.querySelectorAll('p')) {
        const text = p.textContent.trim();
        if (/^表\s*[\d]+[\.-][\d]+/.test(text) && p.nextElementSibling?.tagName === 'TABLE') {
            p.classList.add('table-caption');
        }
    }

    for (const a of document.querySelectorAll('a[href^="#"]')) {
        const id = decodeURIComponent(a.hash.slice(1));
        if (!document.getElementById(id)) throw new Error('无效章节链接：#' + id);
    }
}"""


def print_manual(page, source: Path, folder: Path, css: str) -> PdfReader:
    meta = MANUAL_META[source.stem]
    logo_uri = img_data_uri(BRAND / "maixi-logo.png")

    # 1. 先单独渲染无页眉页脚的全幅 A4 封面页
    cover_html = folder / (source.stem + ".cover.html")
    cover_html.write_text(render_cover_html(source.stem), encoding="utf-8")
    page.goto(cover_html.as_uri())
    page.evaluate(
        "async () => {await document.fonts.ready; await Promise.all([...document.images].map(i => i.decode()));}"
    )
    cover_bytes = page.pdf(
        format="A4",
        display_header_footer=False,
        print_background=True,
        margin={"top": "0mm", "bottom": "0mm", "left": "0mm", "right": "0mm"},
    )

    # 2. 渲染正文页（含迈曦官方页眉 Logo 与纯黑居中页码）
    src = folder / (source.stem + ".html")
    src.write_text(render_html(source, css), encoding="utf-8")
    page.goto(src.as_uri())
    page.evaluate(PREPARE_LAYOUT)
    page.evaluate(
        "async () => {await document.fonts.ready; await Promise.all([...document.images].map(i => i.decode()));}"
    )

    header = (
        '<div style="width:100%;margin:0 20mm;padding-bottom:1.6mm;border-bottom:0.6pt solid #000000;'
        'display:flex;align-items:center;justify-content:space-between;-webkit-print-color-adjust:exact;">'
        f'<img src="{logo_uri}" style="height:6.6mm;width:auto;display:block;" />'
        f'<span style="font-family:\'Times New Roman\',\'SimSun\',serif;font-size:8.5pt;color:#000000;">'
        f'{html.escape(meta["header_title"])}</span>'
        "</div>"
    )
    footer = (
        '<div style="width:100%;margin:0 20mm;text-align:center;'
        "font-family:'Times New Roman','SimSun',serif;font-size:9pt;color:#000000;"
        '-webkit-print-color-adjust:exact;">'
        '<span class="pageNumber"></span>'
        "</div>"
    )

    def pdf_bytes() -> bytes:
        return page.pdf(
            format="A4",
            display_header_footer=True,
            header_template=header,
            footer_template=footer,
            print_background=True,
            outline=True,
            tagged=True,
            margin={"top": "23mm", "bottom": "20mm", "left": "20mm", "right": "20mm"},
        )

    output = pdf_bytes()
    toc = page.locator(".contents a:has(.folio)")
    if toc.count():
        reader = PdfReader(io.BytesIO(output))
        # 正文页码从 1 开始，与页脚 <span class="pageNumber"></span> 完全一致
        numbers = {
            key.lstrip("/"): reader.get_destination_page_number(dest) + 1
            for key, dest in reader.named_destinations.items()
        }
        toc.evaluate_all(
            """(links, pages) => links.forEach(a => {
            const id = decodeURIComponent(a.hash.slice(1));
            if (!pages[id]) throw new Error('目录页码缺失：' + id);
            a.querySelector('.folio').textContent = pages[id];
        })""",
            numbers,
        )
        output = pdf_bytes()
        final = PdfReader(io.BytesIO(output))
        for key, dest in final.named_destinations.items():
            key = key.lstrip("/")
            if key in numbers and final.get_destination_page_number(dest) + 1 != numbers[key]:
                raise ValueError(f"目录页码在排版后发生变化：{key}")

    # 3. 合并封面页 + 正文页（pypdf.append 自动保留并按页偏移修正书签、命名目标与内部跳转链接）
    cover_reader = PdfReader(io.BytesIO(cover_bytes))
    body_reader = PdfReader(io.BytesIO(output))
    merged = PdfWriter()
    merged.append(cover_reader)
    merged.append(body_reader)
    merged_buf = io.BytesIO()
    merged.write(merged_buf)
    merged_buf.seek(0)
    return PdfReader(merged_buf)


def package_links(reader: PdfReader, books: dict[str, PdfReader], destination: Path) -> None:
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
            asset = urlsplit(uri[len(ASSET_PREFIX) :])
            name = unquote(asset.path)
            if name in books:
                remote = books[name]
                location = ArrayObject([NumberObject(0), NameObject("/Fit")])
                if asset.fragment:
                    destinations = {key.lstrip("/"): dest for key, dest in remote.named_destinations.items()}
                    target = destinations[unquote(asset.fragment)]
                    location = ArrayObject(
                        [NumberObject(remote.get_destination_page_number(target)), *target.dest_array[1:]]
                    )
                link[NameObject("/A")] = DictionaryObject(
                    {
                        NameObject("/S"): NameObject("/GoToR"),
                        NameObject("/F"): TextStringObject(name),
                        NameObject("/D"): location,
                    }
                )
            else:
                action[NameObject("/URI")] = TextStringObject(asset.path)
    writer.write(destination)


def find_browser():
    for cmd in ("msedge", "google-chrome", "chromium", "chromium-browser"):
        if exe := shutil.which(cmd):
            return exe
    for env, path in (
        ("ProgramFiles(x86)", "Microsoft/Edge/Application/msedge.exe"),
        ("ProgramFiles", "Google/Chrome/Application/chrome.exe"),
    ):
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
                books[name + ".pdf"] = print_manual(page, DOCS / (name + ".md"), folder, css)
            browser.close()
        for name, reader in books.items():
            package_links(reader, books, folder / name)
        for name, reader in books.items():
            os.replace(folder / name, args.output / name)
            print(f"{name}  {len(reader.pages)} 页")


if __name__ == "__main__":
    main()
