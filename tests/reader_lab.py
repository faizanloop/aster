# SPDX-License-Identifier: GPL-2.0-only
"""Real Aster framebuffer checks with an isolated loopback HTTP fixture."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import secrets
import sys
from time import sleep
from threading import Thread

from guest import Guest, firmware

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.reader_lab import qemu_flags, reconnect_settings

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    p.add_argument("--media",type=Path,default=Path("media/beta"))
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--ovmf",type=Path)
    p.add_argument("--capture",action="store_true")
    p.add_argument("--negative",action="store_true")
    p.add_argument("--micropython",action="store_true",help="test the lean profile without CPython")
    args=p.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    out=args.output.resolve()
    challenge=secrets.token_hex(5)
    pages={"/":f"# Live Aster document\nProof {challenge}\nFetched from a private HTTP server.\n",
           "/status":f"# Lab status\nStatus {challenge}\nThis page is read-only.\n"}
    pages["/markup"] = f"<style>h1{{color:#19493d}}</style><h1>Lab HTML {challenge}</h1><p>Rendered in Aster</p><script>NOT EXECUTED</script>"
    seen=[]
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path not in pages:
                self.send_error(404);return
            seen.append(self.path)
            unsupported=args.negative and self.path=="/status" and seen.count("/status")==2
            body=b"<p>This HTML must not render.</p>\n" if unsupported else pages[self.path].encode("ascii")
            self.send_response(200)
            self.send_header("Content-Type","text/html" if unsupported or self.path=="/markup" else "text/plain; charset=us-ascii")
            self.send_header("Content-Length",str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        def log_message(self,*_): pass
    with ThreadingHTTPServer(("127.0.0.1",0),Handler) as server:
        t=Thread(target=server.serve_forever,daemon=True);t.start()
        reconnect, reconnect_wait = reconnect_settings(args.qemu)
        flags = qemu_flags(server.server_port, reconnect)
        if args.capture: flags += ["-object",f"filter-dump,id=testdump,netdev=lab,file={out / 'wire.pcap'}"]
        opts=dict(iso=(args.media/"Aster12.iso").resolve(),boot_timeout=120,ram=256)
        if args.ovmf:opts.update(firmware=firmware(args.ovmf.resolve()),img=(args.media/"Aster12-UEFI.img").resolve())
        def open_reader(v):
            v.key("f1");v.type_text("reader");v.key("ret")
            v.expect("reader-start","Aster Reader",font=4,color=0x1a2828,timeout=8)
        try:
            with Guest(args.qemu,out,"net",extra=flags,**opts) as v:
                v.wait_for("network: isolated Aster lab NIC ready")
                open_reader(v)
                v.key("1")
                v.expect("reader-live",f"Proof {challenge}",font=1,color=0x1a2828,timeout=13)
                sleep(reconnect_wait)
                v.key("2")
                v.expect("reader-status",f"Status {challenge}",font=1,color=0x1a2828,timeout=13)
                if args.negative:
                    sleep(reconnect_wait)
                    v.key("r")
                    v.expect("reader-rejects-unsupported","Unsupported or malformed lab response.",font=1,color=0x1a2828,timeout=13)
                sleep(reconnect_wait)
                v.key("3")
                v.expect("reader-native-markup",f"Lab HTML {challenge}",font=4,color=0x19493d,timeout=13)
                v.expect("reader-native-markup-body","Rendered in Aster",font=1,color=0x212624,timeout=8)
                assert not v.text_on_screen("NOT EXECUTED",font=1,color=0x212624)
                v.key("h")
                v.expect("reader-back","Read without distractions",font=4,color=0x1a2828)
                v.key("f6")
                v.expect("system-resources","Guest page pool",font=1,color=0x4e605b)
                v.key("f4")
                v.run(('py' if args.micropython else 'py3') + ' print(23*19)',"437","python-regression",timeout=30)
                assert seen==(["/","/status","/status","/markup"] if args.negative else ["/","/status","/markup"]),seen
                v.poweroff()
            with Guest(args.qemu,out,"offline",**opts) as v:
                assert "lab NIC ready" not in v.log.read_text()
                open_reader(v);v.key("1")
                v.expect("reader-offline","Offline. No opt-in lab network is attached.",font=1,color=0x1a2828)
                v.poweroff()
            print(f"PASS: native Aster QEMU guest received private plaintext and HTML fixtures. Fixture proof {challenge}.")
        finally:
            server.shutdown();t.join(3)
if __name__=="__main__":
    main()
