# Brute-force reachability of the d_dlatch "data change, output same as before" branch (cfunc.mod 649-657).
# State = (data, enable, set, reset, out) as stored after the last call at a time point; inputs 0,1,2(U).
import itertools
Z,O,U=0,1,2
def step(old, new):
    d0,e0,s0,r0,out_old=old; d,e,s,r=new
    br=None
    if s!=s0:
        if s==O:
            if r!=O: out = O if out_old!=O else out_old
            else: out = U if out_old!=U else out_old
        else:
            if r!=O:
                if e==O:
                    out = d if out_old!=d else out_old
                else: out=out_old
            else:
                out = Z if out_old!=Z else out_old
    elif r!=r0:
        if r==O:
            if s!=O: out = Z if out_old!=Z else out_old
            else: out = U if out_old!=U else out_old
        else:
            if s!=O:
                if e==O: out = d if out_old!=d else out_old
                else: out=out_old
            else: out = O if out_old!=O else out_old
    else:
        if e!=e0 and r!=O and s!=O:
            if e==O: out = d if out_old!=d else out_old
            else: out=out_old
        else:
            if d!=d0 and r!=O and s!=O:
                if e==O:
                    if out_old!=d: out=d
                    else: out=out_old; br='DATA_SAME'
                else: out=out_old
            else: out=out_old
    return (d,e,s,r,out), br
def init(inp, ic):
    d,e,s,r=inp
    t=ic
    if e==O: t=d
    if s==O and r==Z: t=O
    if s==Z and r==O: t=Z
    if s==O and r==O: t=U
    return (d,e,s,r,t)
seen=set(); fr=[]
for inp in itertools.product(range(3),repeat=4):
    for ic in range(3):
        st=init(inp,ic)
        if st not in seen: seen.add(st); fr.append(st)
hit=[]
while fr:
    st=fr.pop()
    for new in itertools.product(range(3),repeat=4):
        n,br=step(st,new)
        if br: hit.append((st,new))
        if n not in seen: seen.add(n); fr.append(n)
print(len(seen),"reachable states; DATA_SAME hits:",len(hit)); print(hit[:3])
