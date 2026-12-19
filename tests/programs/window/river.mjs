// SPDX-License-Identifier: GPL-2.0-only
import {Canvas, KEY, BOLD, TITLE} from "/lib/aster.mjs";
const c=new Canvas();
c.clear(0xe8efff); c.rect(32,24,416,224,0xffffff,16);
c.circle(73,67,23,0x3365ca);
c.text(112,52,"River",0x12213a,TITLE);
c.text(56,125,"Try it",0x12213a,BOLD);
c.present();
c.listen(e=>{
    if(e.type === KEY){
        console.log('pressed',e.key);
        c.close();
    }
})
