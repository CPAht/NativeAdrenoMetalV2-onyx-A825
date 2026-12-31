# 独立复算（按 Mesa 源码规则，Python 侧重写），用于生成 C++ 测试的 golden
import math
def dru(a,b): return (a+b-1)//b
def align(v,a): return ((v+a-1)//a)*a
TBL=[[(64,128),(64,64),(32,64),(32,32)],
     [(128,128),(128,64),(64,64),(64,32)],
     [(192,128),(192,64),(96,64),(96,32)],
     [(128,256),(128,128),(64,128),(64,64)]]
def ffs1(x): return (x & -x).bit_length()-1
def ss(w,h,s):
    if s==8: return w*2,h*4
    if s==4: return w*2,h*2
    if s==2: return w,h*2
    return w,h
FC_SIZE=2048; FC_BYTES=32576
def layout(w,h,layers,samples,slices,extra_w=0,extra_h=0,base=0,fc=True,dirtrk=False):
    bw,bh=TBL[slices-1][ffs1(samples)]
    W,H=w+extra_w,h+extra_h
    blocks_w=dru(W,bw); blocks_h=dru(H,bh)
    pitch=align(blocks_w*8,64)
    height=slices*blocks_h*16
    slice_pitch=blocks_h*16*pitch*2
    layer_size=slice_pitch*slices
    buffer_size=layer_size*layers
    clear_h=height*layers
    if ((clear_h-1)>>14)>0: return dict(too_tall=True)
    fw,fh=ss(W,H,samples)
    nbx=dru(dru(fw,8),16); nby=dru(dru(fh,8),4)
    fcs=dru(nbx*nby,8)*layers
    if fcs>FC_SIZE: fcs=0
    if fcs:
        fsp=align(slice_pitch*2//256,256)//8
        flp=align(fsp*slices,64)
        fcs=flp*layers
        if fcs>FC_SIZE: fcs=0
    if not fc: fcs=0
    size=buffer_size*2
    fc_off=None
    if fc or dirtrk:
        fc_off=base+size; size+=FC_BYTES
    return dict(pitch=pitch,height=height,slice_pitch=slice_pitch,layer_size=layer_size,
                buffer_size=buffer_size,fc_size=fcs,fc_offset=fc_off,total=size,clear_h=clear_h)
cases=[("1080x2400 s1 L1 sl2",(1080,2400,1,1,2)),
       ("1920x1080 s1 L1 sl2",(1920,1080,1,1,2)),
       ("2560x1440 s1 L6 sl2",(2560,1440,6,1,2)),
       ("1080x2400 s4 L1 sl2",(1080,2400,1,4,2)),
       ("1080x2400 s2 L1 sl2",(1080,2400,1,2,2)),
       ("1080x2400 s8 L1 sl2",(1080,2400,1,8,2)),
       ("512x512 s1 L1 sl1",(512,512,1,1,1)),
       ("512x512 s1 L1 sl4",(512,512,1,1,4)),
       ("1x1 s1 L1 sl2",(1,1,1,1,2)),
       ("128x128 s1 L3 sl3",(128,128,3,1,3)),
       ("8192x8192 s1 L2 sl2",(8192,8192,2,1,2)),
       ("16384 边界",(4096,16384,1,1,2)),
       ("超界",(4096,20000,1,1,2)),
       ]
for name,args in cases:
    r=layout(*args)
    print(name,"->",r)
