import sys
f=sys.argv[1]; n=int(sys.argv[2],0) if len(sys.argv)>2 else 96; off=int(sys.argv[3],0) if len(sys.argv)>3 else 0
d=open(f,'rb').read()[off:off+n]
for i in range(0,len(d),16):
    c=d[i:i+16]
    print('%06x  %-48s %s'%(off+i,' '.join('%02x'%b for b in c),''.join(chr(b) if 32<=b<127 else '.' for b in c)))
