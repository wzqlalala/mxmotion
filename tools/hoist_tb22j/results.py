"""分别解析两个产品通过正式结果入口写出的 .mxmres，不用重算值填补导出。"""
from run_cases import *
import zlib,struct,numpy as np
class Reader:
    def __init__(self,b,pre='<'):
        self.b=memoryview(b)
        self.i=0
        self.pre=pre
    def take(self,n):
        if self.i+n>len(self.b) or n<0:raise ValueError((self.i,n,len(self.b)))
        self.i+=n
        return self.b[self.i-n:self.i]
    def get(self,f):
        z=struct.Struct(self.pre+f)
        return z.unpack(self.take(z.size))
    def num(self):return self.get('i')[0]
    def raw(self):return self.take(max(0,self.num()))
    def text(self):return bytes(self.raw()).decode('utf-16-le' if self.pre=='<' else 'utf-16-be')
    def doubles(self):return np.frombuffer(self.take(self.num()*8),dtype=self.pre+'f8')
def unz(z):
    un=zlib.decompress(z[4:])
    assert len(un)==struct.unpack('>I',z[:4])[0]
    return un
def chunks(buf):
    rd=Reader(buf)
    magic,ver,count=rd.get('III')
    assert (magic,ver,count)==(0x4d584d52,1,1)
    r=Reader(rd.raw())
    for _ in range(r.num()):
        tag=r.text()
        v,comp,n=r.get('IbI')
        raw=r.raw()
        if tag in ('frames','channels','meta','run','flex'):
            yield tag,Reader(unz(raw) if comp else raw)
class Results:
    def __init__(self,path,flex=False):
        self.file=path
        buf=path.read_bytes()
        self.data={}
        self.units={}
        self.poses={}
        self.js={}
        if buf[:4]==b'MXMR':
            self.version='next'
            r=Reader(unz(buf[4:]),'>')
            ver,sid=r.get('ii')
            assert ver in [1,2,3],ver
            self.doc=json.loads(bytes(r.raw()))
            self.frames(r)
            self.channels(r)
            self.flexnum=r.num()
        else:
            self.version='main'
            streams=dict(chunks(buf))
            self.frames(streams['frames'])
            self.channels(streams['channels'])
            self.flexnum=streams['flex'].num()
        if flex and self.flexnum:
            self.first_flex(r if self.version=='next' else streams['flex'])
        if not np.isfinite(self.t).all() or min(np.diff(self.t),default=1.)<=0:raise ValueError('时间戳异常')
    def frames(self,r):
        n=r.num()
        self.t=np.zeros(n)
        for i in range(n):
            self.t[i]=r.get('d')[0]
            for _ in range(r.num()):
                k,*x=r.get('i13d')
                if k not in self.poses:self.poses[k]=np.full((n,13),np.nan)
                self.poses[k][i]=x
            for _ in range(r.num()):
                k,p,v=r.get('idd')
                if k not in self.js:self.js[k]=np.full((n,2),np.nan)
                self.js[k][i]=p,v
    def channels(self,r):
        for _ in range(r.num()):
            cat,num,key,unit,dim=r.text(),r.num(),r.text(),r.text(),r.num()
            full=f'{cat}/{num}/{key}'
            if full in self.data:raise ValueError('重复通道 '+full)
            x=r.doubles()
            self.data[full]=x.reshape(-1,dim)
            self.units[full]=unit
    def __getitem__(self,k):
        a=self.data[k]
        return a[:,0] if a.shape[1]==1 else a
    def first_flex(self,r):
        """本组整车归档的第一个柔性块为上飞臂。绳路可视化块不参与飞臂比较。"""
        def ints():return np.frombuffer(r.take(r.num()*4),dtype=r.pre+'i4')
        def nest():return [r.doubles() for _ in range(r.num())]
        def read_meta():
            self.nmod,self.nhub,self.rho=r.get('iid')
        self.fid,self.body=r.get('ii')
        if self.version=='next':
            read_meta()
            self.reduced,=r.get('b')
        self.xyz0=r.doubles().reshape(-1,3)
        self.face=ints().reshape(-1,3)
        if self.version=='main':self.xyzNodes=nest()
        self.cells=ints().reshape(-1,4)
        if self.version=='next':self.ids=ints()
        else:read_meta()
        self.psi=r.doubles()
        self.anchors=r.doubles()
        if self.version=='next':self.xyzNodes=nest()
        self.hubs=nest()
        self.amplitudes=nest()
        if self.version=='main':
            self.reduced,=r.get('b')
            self.want=r.num()
        self.kind=r.text()
        if self.version=='next':self.residualCount=r.num()
        else:self.cutoff,=r.get('d')
        self.freq=r.doubles()
        self.modes=r.doubles()
        if self.version=='main':
            self.groups=[ints() for _ in range(r.num())]
            self.hubIds=ints()
    def manifest(self):
        return read(self.file.parent/'manifest.json')['models'][self.file.stem]
def load(run,end='next',no=1,flex=False):
    out=WORK/'runs'/run/end
    meta=read(out/'manifest.json')
    name=list(meta['models'])[no-1]
    return Results(out/(name+'.mxmres'),flex)
if __name__=='__main__':
    r=load(sys.argv[1],*(sys.argv[2:3]),**({'no':int(sys.argv[3])} if len(sys.argv)>3 else {}))
    print(r.version,r.t.size,r.t[-1],len(r.poses),len(r.js),len(r.data),r.flexnum)
    for k in sorted(set(s.split('/')[0]for s in r.data)):
        first=next(s.split('/')[1] for s in r.data if s.startswith(k+'/'))
        print(k,first,' '.join(s.split('/')[2] for s in r.data if s.startswith(f'{k}/{first}/')))
    for k in sorted(r.poses):
        a=r.poses[k]
        if np.linalg.norm(a[-1,:3]-a[0,:3])>.005:
            print(k,np.around(a[0,:3],1),np.around(a[-1,:3]-a[0,:3],1),int(abs(a[:,7:10]).max()))
