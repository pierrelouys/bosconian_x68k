import numpy as np
STEP=[16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552]
IDX=[-1,-1,-1,-1,2,4,6,8]
def decode(data, high_nibble_first=False):   # the X68000 plays the LOW nibble first (the default)
    """X68000 MSM6258 ADPCM -> int16 (12-bit signal << 4). Low nibble is played first."""
    out=np.empty(len(data)*2,np.int16); x=0; si=0; k=0
    for b in data:
        for nib in ((b>>4,b&15) if high_nibble_first else (b&15,b>>4)):
            st=STEP[si]; d=st>>3
            if nib&1: d+=st>>2
            if nib&2: d+=st>>1
            if nib&4: d+=st
            x+= -d if nib&8 else d
            x=max(-2048,min(2047,x))
            out[k]=x<<4; k+=1
            si=max(0,min(48,si+IDX[nib&7]))
    return out
