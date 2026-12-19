# SPDX-License-Identifier: GPL-2.0-only
"""Independent multi-source jobs executed entirely by guest user processes."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from guest import Guest, disk_args, firmware
from smoke import ROOT, MEDIA, checks, check
sys.path.insert(0, str(ROOT / "tools"))
import home


files={
    'series.py': '''import sys
from arithmetic import total
n=total(open("samples.csv").read(),int(sys.argv[1]))
print("python",__file__,sys.argv[2],n)
print("value",n,file=open("out.txt","w"))
''',
    'arithmetic.py':'def total(data,factor):\n    return sum(int(x) for x in data.split(","))*factor',
    'samples.csv':'11,9,52,30',
    'helpers.js':'export const apply=(f,t)=>t.map(f).reduce((a,b)=>a+b,0)',
    'sum.mjs':'''import {apply} from "./helpers.js";
let ns=std.loadFile("samples.csv").split(",").map(Number);
console.log("javascript",apply(x=>x**2,ns),scriptArgs[1]);''',
    'compute.h':'int cube(int);',
    'compute.c':'#include "compute.h"\nint cube(int n){return n*n*n;}',
    'entry.c':'''#include "compute.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char **argv){
  int n=atoi(argv[1]); printf("cube %d %d\\n",n,cube(n));
  return 0;
}''',
    'do.hpp':'int power(int);',
    'do.cpp':'#include "do.hpp"\nint power(int n){return n*n*n*n;}',
    'entry.cpp':'''#include "do.hpp"
#include <algorithm>
#include <array>
#include <iostream>
int main(int argc,char **argv){
 std::array<int,4> p{2,5,8,3};
 std::ranges::sort(p);
 std::cout<<argv[1]<<" fourth "<< power(p[2])<<std::endl;
}''',
    'helper.rs':'pub fn transform(v:i32)->i32{v*(v+2)}',
    'plot.rs':'mod helper; fn main(){let n=std::env::args().nth(1).unwrap().parse().unwrap();println!("rust {}",helper::transform(n));}',
    'Main.java':'''class Main {
    public static void main(String[] args) {
      System.out.println("java "+Calc.eval(Integer.parseInt(args[0])));
    }
}''',
    'Calc.java':'class Calc { public static int eval(int n){return n*n-1;} }',
    'isolate.py':'''import os
print("private",os.listdir())
print("hidden",os.path.exists("secret.txt"))
open("samples.csv","w").write("new data")''',
    'secret.txt':'private file',
    'fail.py':'''open("result.txt","w").write("partial")
raise ValueError("no result")''',
}
cases=[
 ('run series.py arithmetic.py samples.csv -o out.txt -- 7 "blue moon"','blue moon 714','python',0),
 ('run sum.mjs helpers.js samples.csv -- vivid','javascript 3806 vivid','js',0),
 ('run entry.c compute.c compute.h -- 7','cube 7 343','cc',0),
 ('gcc entry.c compute.c compute.h -- 12','cube 12 1728','gcc',0),
 ('run entry.cpp do.cpp do.hpp -- test','test fourth 625','cpp',0),
 ('run plot.rs helper.rs -- 100','rust 10200','rs',0),
 ('run Main.java Calc.java -- 33','java 1088','java',0),
 ('run isolate.py samples.csv','hidden False','isolation',0),
 ('run fail.py -o result.txt','ValueError: no result','error',1),
 ('run isolate.py -o secret.txt','already exists','no-clobber',1),
 ('run isolate.py -o nothing.txt','not produced','missing-output',1),
 ('run series.py missing.py','Missing project input','missing-input',1),
]
web_files={
 'panel.jsx': b'''import React from "react"
import {Box} from "./Box"
import data from "./info.json"
export default function Panel() {
    const [n] = React.useState(Number(scriptArgs[1]))
    return <Box caption={data.heading} value={n*2}/>
}''',
 'Box.jsx':b'export function Box({caption,value}) {return <section>{caption}: {value}</section>}',
 'info.json':b'{"heading":"apples & pears"}',
 'items.ts':b'import {median} from "./statistics"; let items: number[]=[7,1,5,6,4];console.log("median",median(items),scriptArgs[1])',
 'statistics.ts':b'export const median = (a:number[]):number => a.sort((x,y)=>x-y)[a.length>>1]',
 'card.tsx':b'interface C {name:string} const Badge=({name}:C)=><strong>{name}</strong>; export default ()=><Badge name="Bob"/>'
}
web_cases = [
    ('run panel.jsx Box.jsx info.json -- 19','<section>apples &amp; pears: 38</section>','jsx',0),
    ('run items.ts statistics.ts -- pears','median 5 pears','typescript',0),
    ('run card.tsx','<strong>Bob</strong>','tsx',0),
    ('react <h1>{7*9}</h1>','<h1>63</h1>','expression',0),
    ('react function App(){const [n]=React.useState(23);return <p>{n*n}</p>}','<p>529</p>','react-hooks',0),
    ('run panel.jsx info.json','Include ./Box','missing-module',1),
    ('ts let f=(x:number):number=>x*7;console.log(f(6))','42','typed',0)
]


def test(qemu, ovmf, out, tmp, tools):
    initial = {k:v.encode() for k,v in files.items()}
    initial.update(web_files)
    initial.update({
        "binary.py":b'open("binary.txt","wb").write(bytes([65,0,66]))',
        "toolong.py":b'open("long.txt","w").write("q"*32768)',
        "arg.py":b'import sys; print("argv",len(sys.argv),repr(sys.argv[1:]))',
        "probe.py":b'print("Total",sum(map(int,open("out.txt").read().split()[1:])))'
    })
    disk=tmp/"Projects.disk"
    disk.write_bytes(home.build(initial))
    with Guest(qemu,out,"projects",ram=1024,tools=tools,home=disk,
               extra=disk_args(MEDIA/"Programs.disk","programs",True)) as vm:
        vm.wait_for("checked read-only tools")
        vm.wait_for("verified Ed25519 catalog")
        vm.key("f4")
        vm.line("tools")
        vm.expect("tools","C++20   ready")
        for cmd,expected,name,status in cases + web_cases:
            vm.run(cmd,expected,name,status)
        vm.run('run binary.py -o binary.txt','Only plain text files','binary-refused',1)
        vm.run('run toolong.py -o long.txt','exceeds the Home text limit','oversize-refused',1)
        vm.run('run arg.py -- "red blue" "" \'7\'',"argv 4 ['red blue', '', '7']","quoted",0)
        vm.run('run arg.py -- "oops',"Unclosed quote in arguments","bad-quote",1)
        vm.run('exec stats 1 3 9',"Mean = 4.3333","after-projects",0)
        log=vm.log.read_text()
        for tool in ("/bin/python3","/bin/js","/bin/tcc","/bin/cc1","/bin/cxx","/bin/as",
                     "/bin/ld","/bin/musl","/tmp/program","/bin/java","/apps/stats"):
            check(f"ELF {tool} ready in ring 3" in log,f"User-mode launch of {tool}")
        check("user trap" not in log,"No unintended CPU exceptions during multi-file jobs")
        vm.poweroff()
    saved, warnings=home.inspect(disk.read_bytes())
    check(saved.files==dict(initial,**{'out.txt':b'value 714\n'}) and not warnings and saved.generation==2,
          "Exactly one named new text output committed, all input bytes unchanged")
    with Guest(qemu,out,"uefi-projects",firmware=firmware(ovmf),ram=256,home=disk) as vm:
        vm.key("f4")
        vm.run("run probe.py out.txt","Total 714","return-file-after-reboot")
        vm.run("run entry.cpp do.cpp do.hpp","Attach the read-only Tools disk","no-compiler",1)
        vm.run("run entry.c compute.c compute.h -- 17","cube 17 4913","uefi-tcc")
        vm.run("run sum.mjs helpers.js samples.csv -- coral","javascript 3806 coral","uefi-modules")
        vm.poweroff()


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu",default="qemu-system-x86_64")
    p.add_argument("--ovmf",type=Path,default=Path("/usr/share/OVMF"))
    p.add_argument("--tools",type=Path,default=MEDIA/"Tools.disk")
    p.add_argument("--evidence",type=Path)
    a=p.parse_args()
    with TemporaryDirectory() as tmp:
        out=(a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True,exist_ok=True)
        test(a.qemu,a.ovmf,out,Path(tmp),a.tools)
    print(len(checks),"checks passed")
