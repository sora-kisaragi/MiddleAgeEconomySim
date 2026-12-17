"""Read-only T/Z journal bridge. Field layout: scripts/validation/village_journal.py at c96fd81."""
import collections as C, csv, hashlib, json, pathlib, struct, sys, zlib

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()

def load(p): return json.loads(p.read_text())

class Wire:
    def __init__(self,b): self.b=b; self.i=0
    def take(self,n):
        assert 0<=n<=len(self.b)-self.i
        i=self.i; self.i+=n; return self.b[i:self.i]
    def u(self): return struct.unpack('<Q',self.take(8))[0]
    def s(self): return struct.unpack('<q',self.take(8))[0]
    def nums(self,n): return struct.unpack('<'+'Q'*n,self.take(8*n))
    def blob(self): return self.take(self.u())
    def opt(self,f):
        a=self.u(); assert a in (0,1); return f() if a else None
    def rows(self,f): return [f() for _ in range(self.u())]
    def pairs(self,k,v): return self.rows(lambda:(k(),v()))
    def mp(self): return self.pairs(self.u,self.u)
    def delta(self,n,f): return self.pairs(lambda:self.nums(n),lambda:self.opt(f))
    def skip(self,n): self.take(n*8)

def frames(p):
    with p.open('rb') as f:
        assert f.read(13)==b'MAES-JOURNAL\x01'; n=0
        while h:=f.read(16):
            n+=1; size,crc,hcrc=struct.unpack('<QII',h)
            assert 9<=size<=16*1024*1024 and zlib.crc32(h[:12])==hcrc
            b=f.read(size); assert len(b)==size and zlib.crc32(b)==crc
            i,k=struct.unpack_from('<QB',b); assert i==n and k in range(1,7)
            yield k,Wire(b[9:])

def command(w):
    tag,cid=w.nums(2); w.blob(); w.u(); clock=w.nums(3); w.u(); w.opt(w.u)
    fixed={4:3,5:4,6:0,7:0,9:3,10:4,12:1,14:3,15:2,17:0,18:3,19:1}
    if tag in fixed: w.skip(fixed[tag])
    elif tag==1: w.u(); w.rows(lambda:w.skip(2)); w.opt(lambda:w.skip(3))
    elif tag==2: w.blob(); w.u()
    elif tag==3: w.skip(3); w.opt(w.u); w.u()
    elif tag in (8,11): w.skip(5+(2 if tag==11 else 0))
    elif tag==13: w.u(); w.mp()
    elif tag==16: w.u(); w.rows(lambda:w.skip(4))
    elif tag==20: w.blob(); w.skip(2); w.rows(w.u)
    elif tag==21: w.mp()
    else: raise ValueError(tag)
    w.skip(6); w.opt(w.u); w.u(); w.opt(w.u); w.opt(w.u); w.u()
    for a,b in [(1,1),(2,1),(1,7),(1,17),(3,8),(2,1),(2,1),(1,2),(1,16),(1,2)]: w.delta(a,lambda b=b:w.skip(b))
    w.delta(1,lambda:(w.skip(5),w.rows(lambda:w.skip(4)),w.u()))
    for a in (1,1,1,2): w.delta(a,w.u)
    w.delta(1,lambda:(w.skip(12),w.mp(),w.opt(w.u),w.opt(w.u)))
    w.delta(1,lambda:w.skip(10)); w.rows(lambda:w.skip(2)); w.opt(lambda:w.skip(3)); w.skip(9)
    trades=w.rows(lambda:(w.nums(12),w.rows(w.u),w.opt(w.u),w.opt(w.u)))
    w.rows(lambda:w.skip(8)); w.rows(lambda:w.skip(10))
    loans=w.rows(lambda:(w.nums(8),w.opt(w.u),w.opt(w.u)))
    w.rows(lambda:w.skip(9)); income=w.rows(lambda:w.nums(12)); spending=w.rows(lambda:w.nums(9))
    w.rows(lambda:w.skip(11)); accounting=w.rows(lambda:(*w.nums(7),w.s(),w.s()))
    cost=w.rows(lambda:(*w.nums(9),w.opt(w.u))); capital=w.rows(lambda:w.nums(8)); w.delta(2,w.u)
    assert w.i==len(w.b),(tag,w.i,len(w.b))
    return cid,clock,trades,loans,income,spending,accounting,cost,capital

def analyze(root):
    root=pathlib.Path(root); run=root/'run'; m=load(run/'manifest.json'); cfg=load(run/'config.json'); d=load(root/'diagnostic.json')
    assert sha(run/'manifest.json')==d['manifest_sha256']; assert sha(run/'journal.bin')==d['journal_sha256']
    assert sha(root/'settings.json')==cfg['source_config_sha256']==d['source_config_sha256']
    assert cfg['source_config_sha256'] in ('b0c61d5b4099f8ba43e4ad69d0b59fdc527972f69a59f6c18e6e2152746e60ed','bd2ab7a25d694214b0e9b8f664c68479482176f1d8f8dd48bc58d75ff27434d7')
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for f in m['files']: assert sha(run/f['path'])==f['sha256'],f['path']
    persons={int(a['actor_id']) for a in cfg['actors'] if a['kind']=='person'}
    owners={int(a['owner']) for a in cfg['actors'] if a['kind']=='business'}
    shops={int(a['actor_id']) for a in cfg['actors'] if a['key'].startswith('b-shop-')}
    daily=C.defaultdict(C.Counter); shop=C.defaultdict(C.Counter); quotes={}; commits=[]; n=0; counts=C.Counter()
    for k,w in frames(run/'journal.bin'):
        n+=1; counts[k]+=1
        if k==4:
            q=w.nums(7); w.opt(w.u); assert w.i==len(w.b); quotes[q[0]]=q
        elif k==5: commits.append(w.u())
        elif k==3:
            cid,clock,trades,loans,income,spending,accounting,cost,capital=command(w); day=clock[0]
            if day<276: continue
            assert day<=365 and not loans and not capital
            for t,_,_,_ in trades:
                _,cmd,dd,phase,seq,q,buyer,seller,prod,units,price,amount=t
                assert cmd==cid and (dd,phase,seq)==clock and amount==units*price
                qt=quotes[q]; assert qt[1:5]==(seller,prod,price,dd)
                if buyer in persons: daily[day,buyer]['spend']+=amount
                if buyer in shops: shop[buyer]['purchase']+=amount
                if seller in shops: shop[seller]['sales']+=amount
            for _,_,_,_,kind,payer,recipient,gross,net,tax,_,_ in income:
                assert gross==net+tax
                if recipient in persons: daily[day,recipient].update({('wage' if kind==0 else 'distribution'):gross,'tax':tax})
                if payer in shops: shop[payer]['wage' if kind==0 else 'distribution']+=gross
            for _,_,_,_,recipient,kind,req,paid,unmet in spending:
                assert req==paid+unmet
                if recipient in persons:
                    assert kind==0; daily[day,recipient]['support']+=paid
            for _,_,_,_,actor,kind,amount,profit,op in accounting:
                if actor in shops: shop[actor].update({f'acct_{kind}':amount,'profit':profit,'operating_cash':op})
    assert commits==list(range(1,366))
    groups=C.defaultdict(C.Counter); last={}
    for day in range(275,366):
        with (run/f'day-{day}'/'actors.csv').open() as f: rows={int(x['actor_id']):x for x in csv.DictReader(f)}
        for actor in persons:
            x=rows[actor]; cash=int(x['cash']); g='owner' if actor in owners else 'nonowner'
            if day>275:
                r=daily[day,actor]; delta=cash-last[actor]; assert delta==r['wage']+r['distribution']-r['tax']+r['support']-r['spend'],(day,actor,delta,r)
                assert (r['wage'],r['distribution'],r['tax'])==tuple(int(x[k]) for k in ('wage_gross','distribution_gross','income_tax'))
                groups[g].update(r); groups[g]['net']+=delta
            last[actor]=cash
    exp=d['circulation']['recurring_flows']
    for k,v in [('wage','household_wages'),('distribution','household_distributions'),('tax','household_tax'),('support','household_support'),('spend','household_living_spend')]: assert sum(g[k] for g in groups.values())==int(exp[v])
    assert sum(x['operating_cash'] for x in shop.values())==int(d['circulation']['stage_operating_cash']['shop'])
    return dict(frames=n,frame_counts=counts,committed_days=len(commits),manifest_files=len(m['files']),person_days=9000,groups=groups,shops=shop,journal_sha=d['journal_sha256'])

if __name__=='__main__': print(json.dumps(analyze(sys.argv[1]),sort_keys=True,indent=2))
