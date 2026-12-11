import sys; sys.path.insert(0,sys.argv[1]+'/tools')
import numpy as np, x68k
from PIL import Image
D=sys.argv[1]+'/data/orig_x68k/'
G,_=x68k.load_palette(D+'BOSCOLG.DAT'); S,SR=x68k.load_palette(D+'BOSCOLS.DAT')
print('G[8]',G[8])
font=x68k.tiles4(open(D+'PCGDATA.DAT','rb').read())
code=open(D+'BOSC.X','rb').read()[64:]
def recs(a):
    m={}
    while True:
        x,y,p=code[a:a+3]; a+=3
        while True:
            c=code[a]; a+=1
            if c<2: break
            m[(x,y)]=m.get((x,y),[])
            t=(c-0x20 if c<0x60 else c)+(p<<8); m[(x,y)].append(t); x+=1
        if c==0: return m
def newmap(): return np.zeros((64,64),np.int32)
def put(mp,a):
    x=y=0;p=0;a0=a
    while True:
        x,y,p=code[a:a+3]; a+=3
        while True:
            c=code[a]; a+=1
            if c<2: break
            mp[y,x]=(c-0x20 if c<0x60 else c)+(p<<8); x+=1
        if c==0: return
mp=newmap(); put(mp,0xd201); put(mp,0x9d52)
# 7c74: two 7-wide rows (skip)
fb=np.zeros((256,256,3),np.uint8)
gv=np.full((256,512),8,np.uint8)
logo=np.frombuffer(open(D+'LOGO.GRD','rb').read(),np.uint8).reshape(80,192)
gv[64:144,256:448]=logo
fb[:]=G[gv[:,256:512][:, :256]] if False else G[np.roll(gv,-256,1)[:,:256]]
def bg(mp,sx,sy):
    for ty in range(32):
        for tx in range(32):
            e=mp[(ty+sy//8)%64,(tx+sx//8)%64]
            t=font[e&255]; pal=S[((e>>8)&15)*16:((e>>8)&15)*16+16]
            m=(t>0)&(SR[((e>>8)&15)*16+t]!=0)
            blk=fb[ty*8:ty*8+8,tx*8:tx*8+8]
            blk[m]=pal[t][m]
bg(mp,0,256); bg(mp,0,0)
Image.fromarray(fb).resize((768,768),Image.NEAREST).save(sys.argv[2])
