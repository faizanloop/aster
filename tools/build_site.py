#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Build only Aster's static website with deployment-derived metadata."""
from argparse import ArgumentParser
from html import escape
import json
from pathlib import Path
import re
from shutil import copyfile
from urllib.parse import urlsplit

ROOT=Path(__file__).resolve().parents[1]
TITLE="Aster12 Workshop"
DESCRIPTION="Experimental native x86-64 desktop operating system, tested in QEMU."
ASSETS=("style.css","aster.svg","reader.png","code.png","site.js",
        "scene-0.png","scene-1.png","scene-2.png","scene-3.png")
GUIDES={
    "testing.html": ("Test Aster12 in QEMU", "Build Core on Linux and verify BIOS and UEFI boot paths in disposable virtual machines."),
    "architecture.html": ("Aster12 OS architecture", "Follow the x86-64 boot process, native desktop renderer and application profiles.")
}


def verified_url(value):
    if not re.fullmatch(r"https://[A-Za-z0-9.-]+(?:/[A-Za-z0-9._~/-]*)?",value):
        raise ValueError("Expected an HTTPS site or repository URL without credentials, query, or fragment")
    parts=urlsplit(value)
    if not parts.hostname or "." not in parts.hostname or any(p in (".","..") for p in parts.path.split("/")):
        raise ValueError("Expected a public-style HTTPS hostname and normal path")
    return value.rstrip("/")


def build(output,base=None,repo=None):
    # Do not overwrite existing output, repository files, or stale artifacts.
    if base: base=verified_url(base)+"/"
    if repo: repo=verified_url(repo)
    template=(ROOT/"site/index.html").read_text(encoding="utf-8")
    if template.count("<!-- deployment metadata -->")!=1:
        raise ValueError("Expected exactly one deployment metadata slot")
    tags=['<meta name="robots" content="noindex, nofollow">']
    if base:
        e=lambda s:escape(s,quote=True)
        image=base+"assets/reader.png"
        tags=[
            f'<link rel="canonical" href="{e(base)}">',
            f'<meta property="og:url" content="{e(base)}">',
            f'<meta property="og:image" content="{e(image)}">',
            '<meta property="og:image:alt" content="Aster12 native Reader in QEMU">',
            '<meta property="og:image:width" content="1280">',
            '<meta property="og:image:height" content="720">',
            f'<meta name="twitter:image" content="{e(image)}">',
        ]
        record={"@context":"https://schema.org","@type":"SoftwareSourceCode",
                "name":TITLE,"description":DESCRIPTION,"url":base,
                "programmingLanguage":["C","Python","Rust"],
                "version":"0.4.2",
                "license":"https://www.gnu.org/licenses/old-licenses/gpl-2.0.html"}
        if repo:
            record["codeRepository"]=repo
        data=json.dumps(record,ensure_ascii=True).replace("<","\\u003c")
        tags.append('<script type="application/ld+json">'+data+'</script>')
    page=template.replace("<!-- deployment metadata -->","\n".join(tags))
    if repo:
        page=page.replace("https://github.com/faizanloop/aster",repo)
        original='<a class="secondary" href="#proof" data-source>See the tests'
        replacement='<a class="secondary" href="'+escape(repo,quote=True)+'">Browse the source'
        if page.count(original)!=1:
            raise ValueError("Expected exactly one source-link slot")
        page=page.replace(original,replacement)
    output.mkdir(parents=True,exist_ok=False)
    dest=output/"assets"
    dest.mkdir()
    for name in ASSETS:
        source=ROOT/"site/assets"/name
        if source.is_symlink():
            raise ValueError("Assets must be regular files")
        copyfile(source,dest/name)
    (output/"index.html").write_text(page,encoding="utf-8")
    (output/".nojekyll").write_text("",encoding="utf-8")
    copyfile(ROOT/"site/LICENSE",output/"LICENSE")
    for filename,(title,description) in GUIDES.items():
        content=(ROOT/"site"/filename).read_text(encoding="utf-8")
        if repo:
            content=content.replace("https://github.com/faizanloop/aster",repo)
        meta='<meta name="robots" content="noindex, nofollow">'
        if base:
            url=base+filename
            guide={"@context":"https://schema.org","@type":"TechArticle","headline":title,
                   "url":url,"description":description,"isPartOf":{"@id":base}}
            meta=(f'<link rel="canonical" href="{e(url)}">'
                  f'<meta property="og:url" content="{e(url)}">'
                  f'<meta property="og:image" content="{e(base)}assets/scene-0.png">'
                  f'<script type="application/ld+json">{json.dumps(guide)}</script>')
        mast=page[page.index("<body>"):page.index('  <section class="hero"')]
        footer=page[page.index("<footer"):page.index('<script src="assets/site.js"')]
        html=(f'<!doctype html><html lang="en"><head><meta charset="utf-8">'
              f'<title>{escape(title)} | Aster12 Workshop</title>'
              f'<meta name="viewport" content="width=device-width, initial-scale=1">'
              f'<meta name="description" content="{escape(description)}">'
              f'<meta property="og:title" content="{escape(title)}">'
              f'<link rel="stylesheet" href="assets/style.css">{meta}</head>'
              +mast.replace('href="#proof"', 'href="./#proof"')
              +'<article>'+content+'</article></main>'+footer+'</body></html>')
        (output/filename).write_text(html,encoding="utf-8")
    if base:
        entries="".join(f"<url><loc>{escape(base+name)}</loc></url>" for name in ("",*GUIDES))
        sitemap=('<?xml version="1.0" encoding="UTF-8"?>\n'
                 '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">'
                 +entries+'</urlset>\n')
        (output/"sitemap.xml").write_text(sitemap,encoding="utf-8")
        # A project-path robots.txt is not a host-wide crawler directive.
        if urlsplit(base).path=="/":
            (output/"robots.txt").write_text("User-agent: *\nAllow: /\nSitemap: "+base+"sitemap.xml\n",encoding="utf-8")
    summary=(ROOT/"site/llms.txt").read_text(encoding="utf-8")
    if base: summary+="\nProject page: "+base+"\n"
    if base:
        for name,(title,_) in GUIDES.items():
            summary+=f"- [{title}]({base}{name})\n"
    if repo: summary+="Source repository: "+repo+"\n"
    (output/"llms.txt").write_text(summary,encoding="utf-8")


if __name__=="__main__":
    p=ArgumentParser(description=__doc__)
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--base-url")
    p.add_argument("--repo-url")
    a=p.parse_args()
    try:
        build(a.output,a.base_url,a.repo_url)
    except (OSError,ValueError) as exc:
        p.exit(1,f"Site build failed: {exc}\n")
