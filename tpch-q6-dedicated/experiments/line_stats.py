import numpy as np,struct
p='../data/lineitem_sf10.bin';n,s,*o=struct.unpack_from('<qq4q',open(p,'rb').read(4096),16)
P,D,Q=[np.memmap(p,'<f8','r',x,n) for x in o[:3]];S=np.memmap(p,'<i4','r',o[3],n)
N=n//512*512
d=(S[:N]>=8766)&(S[:N]<9131);b=d&(D[:N]>=.05)&(D[:N]<=.07);q=b&(Q[:N]<24)
q0=Q[:N]<24; dd=d&q0
for nm,m in (('date',d),('date&disc',b),('all',q),('date&qty',dd),('disc only',(D[:N]>=.05)&(D[:N]<=.07))):
  print(nm,'row %.4f'%m.mean(),*(f'line{k//8}: {m.reshape(-1,k).any(1).mean():.4f}' for k in (8,16,64,512)))
g=d.reshape(-1,8).any(1); r=np.diff(np.flatnonzero(np.diff(g.astype(int)))); print('mean run',r.mean())
