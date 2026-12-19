import numpy as np, sys
z=np.load(sys.argv[1]); d=z['digital']; c=z['current_uA']
u,n=np.unique(d,return_counts=True); print('digital values', dict(zip(u.tolist(),n.tolist())))
fs=100000
# 10 ms average current profile, print segments above 2 mA
w=1000; m=c[:len(c)//w*w].reshape(-1,w).mean(1)
print('10ms bins > 2000 uA:', [(round(i*0.01,2), int(v)) for i,v in enumerate(m) if v>2000][:60])
print('mean last 2 s', c[-2*fs:].mean())
