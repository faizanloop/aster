# SPDX-License-Identifier: GPL-2.0-only
from html.parser import HTMLParser
import json
from pathlib import Path
import tempfile
import unittest
import sys
from xml.etree import ElementTree

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from build_site import ASSETS, build, verified_url


class Page(HTMLParser):
    def __init__(self,html):
        super().__init__()
        self.ids=set()
        self.metas={}
        self.links=[]
        self.sections=0
        self.ld=None
        self.read_ld=False
        self.feed(html)

    def handle_starttag(self,tag,attrs):
        a=dict(attrs)
        if a.get("id"):
            if a["id"] in self.ids: raise ValueError("duplicate page id")
            self.ids.add(a["id"])
        if tag=="meta": self.metas[a.get("name",a.get("property"))]=a.get("content")
        if tag=="section": self.sections+=1
        if tag in ("img","link","a"):
            self.links.append((tag,a))
        if tag=="script" and a.get("type")=="application/ld+json":
            self.read_ld=True

    def handle_endtag(self,tag):
        if tag=="script": self.read_ld=False

    def handle_data(self,data):
        if self.read_ld: self.ld=json.loads(data)


class StaticSite(unittest.TestCase):
    def target(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        return Path(tmp.name)/"pages"

    def test_local_preview_no_crawl_no_fake_url(self):
        out=self.target()
        build(out)
        page=Page((out/"index.html").read_text())
        self.assertEqual(page.metas["robots"],"noindex, nofollow")
        self.assertNotIn("og:url",page.metas)
        self.assertFalse((out/"sitemap.xml").exists())
        self.assertIsNone(page.ld)

    def test_project_path_metadata_assets_and_anchors(self):
        out=self.target()
        base="https://example.github.io/aster"
        repo="https://github.com/example/aster"
        build(out,base,repo)
        page=Page((out/"index.html").read_text())
        self.assertEqual(page.metas["og:image"],base+"/assets/reader.png")
        self.assertEqual(page.ld["codeRepository"],repo)
        self.assertEqual(page.ld["url"],base+"/")
        self.assertIn(("link",{"rel":"canonical","href":base+"/"}),page.links)
        self.assertEqual(ElementTree.parse(out/"sitemap.xml").getroot()[0][0].text,base+"/")
        self.assertFalse((out/"robots.txt").exists())
        self.assertEqual(sorted(x.name for x in (out/"assets").iterdir()),sorted(ASSETS))
        self.assertGreaterEqual(page.sections,4)
        for tag, a in page.links:
            href=a.get("href") or a.get("src")
            if not href: continue
            if href.startswith("#"): self.assertIn(href[1:],page.ids)
            if href.startswith("assets/"): self.assertTrue((out/href).is_file())
            if tag=="img": self.assertIn("alt",a)

    def test_guides_and_preview_assets(self):
        out=self.target()
        base="https://example.github.io/aster/"
        build(out,base,"https://github.com/example/aster")
        urls=[node[0].text for node in ElementTree.parse(out/"sitemap.xml").getroot()]
        self.assertEqual(set(urls),{base,base+"testing.html",base+"architecture.html"})
        for name in ("testing.html","architecture.html"):
            page=Page((out/name).read_text())
            self.assertEqual(page.ld["url"],base+name)
            self.assertEqual(page.ld["@type"],"TechArticle")
            self.assertIn(base+name,(out/"llms.txt").read_text())
            for tag,a in page.links:
                path=a.get("href") or a.get("src")
                if path.startswith("#"):
                    self.assertIn(path[1:],page.ids)
                elif not path.startswith("https:"):
                    self.assertTrue((out/path.split("#")[0]).exists(),path)
        for n in range(3):
            data=(out/"assets"/f"scene-{n}.png").read_bytes()
            self.assertEqual(int.from_bytes(data[16:20],"big"),1280)
            self.assertEqual(int.from_bytes(data[20:24],"big"),720)

    def test_root_robots_points_at_sitemap(self):
        out=self.target()
        build(out,"https://aster.example")
        self.assertIn("Sitemap: https://aster.example/sitemap.xml",(out/"robots.txt").read_text())

    def test_invalid_urls_and_existing_output(self):
        for bad in ("http://example.org","https://u@example.org","https://example.org/a?b=3","https://example.org/../a"):
            with self.assertRaises(ValueError): verified_url(bad)
        out=self.target();out.mkdir()
        with self.assertRaises(FileExistsError): build(out)


if __name__=="__main__":
    unittest.main()
