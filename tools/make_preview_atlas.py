# SPDX-License-Identifier: GPL-2.0-only
# Replacement atlas: original Aster font format, installed host fonts only.
import struct
from PIL import Image,ImageDraw,ImageFont
from pathlib import Path
sans='/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf';bold='/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf';mono='/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'
specs=[(sans,13),(sans,15),(bold,14),(bold,17),(bold,22),(bold,36),(mono,15),(mono,13)]
atlas=bytearray(8*95*len(specs))
for k,(font,size) in enumerate(specs):
 f=ImageFont.truetype(font,size)
 for code in range(32,127):
  c=chr(code);x,y,r,b=f.getbbox(c,anchor='ls');w,h=r-x,b-y
  struct.pack_into('<Ibbbb',atlas,8*(k*95+code-32),len(atlas),x,y+round(size*.71),w,h);atlas.append(round(f.getlength(c)))
  if w*h:
   im=Image.new('L',(w,h));ImageDraw.Draw(im).text((-x,-y),c,fill=255,font=f,anchor='ls');data=list(im.getdata())+[0];atlas.extend((data[n]&240)|(data[n+1]>>4) for n in range(0,w*h,2))
Path('user/fonts.bin').write_bytes(atlas)
