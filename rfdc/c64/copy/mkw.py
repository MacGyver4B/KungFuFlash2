# C64 tables for the write part - sendtab.bin (send tables) and wtab.inc (interleave orders, x109/x108)
S=[bytearray(256) for _ in range(4)]
def bit(b,i): return (b>>i)&1
for b in range(256):
    pairs=[(bit(b,5),bit(b,7)),(bit(b,4),bit(b,6)),(bit(b,1),bit(b,3)),(bit(b,0),bit(b,2))]
    for k,(d,c) in enumerate(pairs): S[k][b]=0x07|(d<<5)|(c<<4)
open('sendtab.bin','wb').write(b''.join(S))
# check - calculate the drive side (DATA low -> bit 0 = 1, CLK low -> bit 2 = 1)
def drv(vals,const=0x60):
    rs=[const|((v>>5)&1)|(((v>>4)&1)<<2) for v in vals]
    a=rs[0]; a=(a<<1)&255; a^=rs[1]; a=(a<<3)&255; a^=rs[2]; a=(a<<1)&255; a^=rs[3]; return a
kd=drv([0x07]*4)
ok=all((drv([S[k][b] for k in range(4)])^kd)==b for b in range(256))
print('receive in the drive matches:', ok)
def il(n,step):
    used=[False]*n; out=[]; p=0
    for _ in range(n):
        while used[p]: p=(p+1)%n
        out.append(p); used[p]=True; p=(p+step)%n
    return out
inc=[]
for n,st in ((21,4),(19,4),(18,4),(17,4)): inc.append(f'ord{n}   .byt '+','.join(map(str,il(n,st))))
for n in (18,17): inc.append(f'ord{n}i3 .byt '+','.join(map(str,il(n,3))))   # interleave 3 if the speed allows it
inc.append('ord19i3 .byt '+','.join(map(str,il(19,3))))
m109=[109*i for i in range(23)]; m108=[108*i for i in range(23)]
inc.append('m109lo  .byt '+','.join(str(x&255) for x in m109)); inc.append('m109hi  .byt '+','.join(str(x>>8) for x in m109))
inc.append('m108lo  .byt '+','.join(str(x&255) for x in m108)); inc.append('m108hi  .byt '+','.join(str(x>>8) for x in m108))
open('wtab.inc','w').write('\n'.join(inc)+'\n')
