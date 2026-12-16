# Tables T0..T3 for the drive (n3drv, tables.bin) and the constant K for the C64
T=bytearray(1024)
for k in range(4):
    for b in range(256):
        d=(b>>(2*k+1))&1; c=(b>>(2*k))&1
        T[k*256+b]=((1-d)<<1)|((1-c)<<3)
open('tables.bin','wb').write(T)
def c64(pb_list, low=7):
    rs=[]
    for pb in pb_list:
        dat=0 if pb&2 else 1; clk=0 if pb&8 else 1
        rs.append(dat<<7|clk<<6|low)
    a=rs[0]
    for r in rs[1:]: a=(a>>2)^r
    return a&255
K=c64([0x0a,0x0a,0x0a,0x0a])
print('K = $%02x'%K)
ok=all((c64([T[k*256+b] for k in range(4)])^K)==b for b in range(256))
print('tables and K match:', ok)
