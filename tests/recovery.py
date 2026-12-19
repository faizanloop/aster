# SPDX-License-Identifier: GPL-2.0-only
"""Recovery is opt-in, survives abrupt VM exit and never edits a saved file."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import time
from guest import Guest, firmware
from smoke import ROOT, MEDIA, check, checks

INK = 0x1a2828

sys.path.insert(0,str(ROOT / "tools"))
import home


def test(qemu,ovmf,out,tmp,micropython=False):
    suffix = "mpy" if micropython else "py"
    original_name = f"work.{suffix}"
    recovered_name = f"recovered.{suffix}"
    path=tmp/"test.disk"
    original=b'print("base",13*7)'
    initial=home.build({original_name:original})
    path.write_bytes(initial)
    with Guest(qemu,out,"off",home=path,ram=96) as v:
        v.key("ctrl-n")
        v.type_text("Private unsaved note")
        time.sleep(2.7)
    check(path.read_bytes()==initial,"No draft bytes or metadata written at default settings")
    with Guest(qemu,out,"capture",home=path,ram=96) as v:
        v.key("f7")
        v.save("journal-off")
        v.key("j")
        v.expect("enable-drafts","Turn on draft recovery?",color=INK,font=4)
        v.key("ret")
        v.wait_for("recovery: enabled")
        v.key("f1")
        v.line(original_name)
        v.key("ctrl-end")
        v.type_text('\nprint("change",17*5)')
        v.wait_for("recovery: committed slot 0",timeout=7)
        v.save("journal-first")
        first=path.read_bytes()
        v.type_text('\nprint("latest",23*9)')
        v.key("ctrl-tab")
        v.type_text("second draft")
        v.wait_for("recovery: committed slot 0",count=2,timeout=7)
        v.wait_for("recovery: committed slot 1",timeout=7)
        v.save("journal-second")
        # QMP quit without issuing any Aster power or save request.
    image=path.read_bytes()
    check(image[:8448*512]==initial[:8448*512] and image[8984*512:]==initial[8984*512:],
          "Recovery left document banks and unrelated sectors intact")
    before=original+b'\nprint("change",17*5)'
    expected=before+b'\nprint("latest",23*9)'
    journal,problems=home.drafts(image)
    check(journal[0].data==expected and journal[1].data==b"second draft" and not problems,
          "Offline decoder read both uncommitted tabs")
    with Guest(qemu,out,"recover-uefi",home=path,ram=256,firmware=firmware(ovmf)) as v:
        v.wait_for("available slot mask 3")
        v.expect("recover-drafts","Recover drafts?",color=INK,font=4)
        v.key("ret")
        v.expect("recovered-code",f"Copy of {original_name}",color=INK,font=3)
        v.key("ctrl-ret")
        v.done(0)
        v.expect("run-recovered","latest 207")
        v.key("f3")
        v.key("ctrl-s")
        v.line(recovered_name)
        v.wait_for("committed generation 2")
        v.wait_for("recovery: erased slot 0")
        v.key("ctrl-tab")
        v.expect("second-copy","second draft",color=0x12213a,font=6)
        v.key("ctrl-s")
        v.line("second.txt")
        v.wait_for("committed generation 3")
        v.wait_for("recovery: erased slot 1")
        v.poweroff()
    saved=path.read_bytes()
    docs,warning=home.inspect(saved)
    check(docs.files=={original_name:original,recovered_name:expected,"second.txt":b"second draft"}
          and not warning,"Both recovered tabs were saved separately and the original did not change")
    check(not any(saved[8464*512:8984*512]),"Saving cleared both physical recovery copies for both tabs")
    with Guest(qemu,out,"after-save",drive=path,ram=96) as v:
        v.wait_for("available slot mask 0")
        v.key("f4")
        v.run(f"run {recovered_name}","latest 207","persisted-recovery")
        v.key("f7")
        v.key("j")
        v.key("ret")
        v.wait_for("recovery: disabled")
        v.key("ctrl-n")
        v.type_text("this stays in RAM")
        time.sleep(2.5)
    check(not any(path.read_bytes()[8448*512:8984*512]),"Disabling recovery clears its region and suspends further writes")
    interrupted=bytearray(image)
    interrupted[8449*512:8450*512]=bytes(512)
    path.write_bytes(interrupted)
    with Guest(qemu,out,"torn-policy",drive=path) as v:
        v.wait_for("invalid policy, disabled")
        v.key("ctrl-n")
        v.type_text("no new writes")
        time.sleep(2.5)
    check(path.read_bytes()==interrupted,"One valid opt-in sector alone grants no authority to save drafts")
    for name,offset in (("bad-draft",(8464+1)*512),("bad-header",8464*512+425)):
        damaged=bytearray(image)
        damaged[offset]^=8
        path.write_bytes(damaged)
        journal,problems=home.drafts(damaged)
        check(journal[0].data==before and bool(problems),f"{name} ignored a damaged newest copy")
        with Guest(qemu,out,name,drive=path) as v:
            v.wait_for("damaged copy ignored")
            v.key("ret")
            v.key("ctrl-ret")
            v.done(0)
            v.expect(name+"-fallback","change 85")
            check(not v.text_on_screen("latest 207"),"Guest used the complete previous version")
        check(path.read_bytes()==damaged,"Automatic recovery issued no disk writes")
    path.write_bytes(first)
    with Guest(qemu,out,"discard",drive=path) as v:
        v.wait_for("available slot mask 1")
        v.key("d")
        v.key("esc")
        v.expect("cancel-discard","Recover drafts?",color=INK,font=4)
        v.key("d")
        v.key("ret")
        v.wait_for("recovery: erased slot 0")
        v.poweroff()
    check(not any(path.read_bytes()[8464*512:8984*512]),"Explicit discard removed only the recovery copies")
    check(home.inspect(path.read_bytes())[0].files=={original_name:original},"Discard preserved every saved document")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    p.add_argument("--ovmf",type=Path,default=Path("/usr/share/OVMF"))
    p.add_argument("--evidence",type=Path)
    p.add_argument("--micropython",action="store_true",help="use .mpy in builds without CPython")
    a=p.parse_args()
    with TemporaryDirectory() as tmp:
        out=(a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True,exist_ok=True)
        test(a.qemu,a.ovmf,out,Path(tmp),a.micropython)
    print(len(checks),"checks passed")
