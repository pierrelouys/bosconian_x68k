import sys,capstone
f=sys.argv[1]; start=int(sys.argv[2],0); n=int(sys.argv[3],0); hdr=int(sys.argv[4],0) if len(sys.argv)>4 else 64
d=open(f,'rb').read()[hdr:]
md=capstone.Cs(capstone.CS_ARCH_M68K,capstone.CS_MODE_M68K_000); md.skipdata=True
for i in md.disasm(d[start:start+n*8],start):
    print('%06x  %-20s %s %s'%(i.address,i.bytes.hex(),i.mnemonic,i.op_str))
    n-=1
    if n<=0: break
