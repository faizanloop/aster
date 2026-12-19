# SPDX-License-Identifier: GPL-2.0-only
import ctypes
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]


class Page(ctypes.Structure):
    _fields_=[("background",ctypes.c_uint32),("ink",ctypes.c_uint32),
              ("heading",ctypes.c_uint32),("padding",ctypes.c_uint),("body",ctypes.c_char*4096),("link_count",ctypes.c_uint),
              ("links",(ctypes.c_char*24)*8)]


class WebDocument(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp=tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        lib=Path(tmp.name)/"webdoc.so"
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-Wall","-Wextra","-Werror",
                        "-shared","-fPIC","-I"+str(ROOT/"include"),str(ROOT/"user/webdoc.c"),"-o",str(lib)],check=True)
        cls.parse=ctypes.CDLL(str(lib)).web_document
        cls.parse.argtypes=[ctypes.c_char_p,ctypes.c_size_t,ctypes.POINTER(Page)]
        cls.parse.restype=ctypes.c_int

    def page(self, html):
        p=Page()
        return self.parse(html,len(html),ctypes.byref(p)),p

    def test_headings_and_entities(self):
        ok,p=self.page(b"<h1>Field &amp; Lab</h1><p>Hello &lt;guest&gt;.</p>")
        self.assertTrue(ok)
        self.assertEqual(p.body,b"# Field & Lab\nHello <guest>.")

    def test_supported_css(self):
        ok,p=self.page(b"<style>body {color: #112233;background-color:#aabbcc; padding:32px;} h1 {color:#003344}</style><h1>Hello</h1>")
        self.assertTrue(ok)
        self.assertEqual((p.ink,p.background,p.padding,p.heading),(0x112233,0xaabbcc,32,0x003344))

    def test_unknown_style_keeps_defaults(self):
        _,p=self.page(b"<style>body{background:url(pic);padding:999px;color:invalid}</style><p>Home</p>")
        self.assertEqual((p.ink,p.background,p.padding),(0x212624,0xf4f4f1,24))

    def test_inert_remote_and_active_elements(self):
        _,p=self.page(b'<title>Title metadata</title><!-- note --><script>console.log(1)</script><img src="example.jpg"><iframe>Inline frame</iframe><p>Visible words</p>')
        self.assertEqual(p.body,b"Visible words")

    def test_document_limit(self):
        self.assertEqual(self.page(b"x"*8193)[0],0)
        ok,p=self.page(b"x"*4096)
        self.assertTrue(ok)
        self.assertEqual(len(p.body),4095)

    def test_quotes_and_lists(self):
        _,p=self.page(b'<div title="a>b"><ul><li>One<li>Two</ul><pre>a  b\n c</pre></div>')
        self.assertEqual(p.body,b"- One\n- Two\na  b\n c")

    def test_identical_local_links_are_one_destination(self):
        ok,p=self.page(b"<a class='nav' href='guide.html'>Guide</a> <a HREF=\"guide.html\">Again</a>")
        self.assertTrue(ok)
        self.assertEqual(p.body,b"[1] Guide [1] Again")
        self.assertEqual(p.link_count,1)
        self.assertEqual(p.links[0].value,b"guide.html")

    def test_out_of_scope_addresses_remain_text(self):
        html = (b"<a href='https://example.com/guide.html'>Web</a> "
                b"<a href='../guide.html'>Parent</a> "
                b"<a href='guide.html#intro'>Fragment</a> "
                b"<a href='guide.html' href='other.html'>Ambiguous</a>")
        ok,p=self.page(html)
        self.assertTrue(ok)
        self.assertEqual(p.body,b"Web Parent Fragment Ambiguous")
        self.assertEqual(p.link_count,0)

    def test_eight_unique_links_and_no_unquoted_values(self):
        html=b"".join(f"<p><a href='page{i}.html'>Link {i}</a></p>".encode() for i in range(10))
        html+=b"<a href=extra.html>Unquoted</a>"
        _,p=self.page(html)
        self.assertEqual(p.link_count,8)
        self.assertEqual(p.links[7].value,b"page7.html")
        self.assertIn(b"\nLink 8\nLink 9\nUnquoted",p.body)


if __name__=="__main__":
    unittest.main()
