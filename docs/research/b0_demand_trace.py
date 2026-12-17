"""Read-only frozen B0 journal demand reconstruction. Run on extracted B0 run directory.
No simulation, no acceptance decision. Wire layout matches MAES-JOURNAL v1.
"""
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
    intents=w.delta(1,lambda:(w.nums(12),w.mp(),w.opt(w.u),w.opt(w.u)))
    orders=w.delta(1,lambda:w.nums(10)); w.rows(lambda:w.skip(2)); w.opt(lambda:w.skip(3)); w.skip(9)
    trades=w.rows(lambda:(w.nums(12),w.rows(w.u),w.opt(w.u),w.opt(w.u)))
    w.rows(lambda:w.skip(8)); w.rows(lambda:w.skip(10)); w.rows(lambda:(w.skip(8),w.opt(w.u),w.opt(w.u)))
    w.rows(lambda:w.skip(9)); w.rows(lambda:w.skip(12)); w.rows(lambda:w.skip(9)); events=w.rows(lambda:w.nums(11))
    w.rows(lambda:w.skip(9)); w.rows(lambda:(w.skip(9),w.opt(w.u))); w.rows(lambda:w.skip(8)); w.delta(2,w.u)
    assert w.i==len(w.b),(tag,w.i,len(w.b))
    return cid,clock,intents,orders,trades,events

def analyze(p):
    m=load(p/'manifest.json');cfg=load(p/'config.json');eco=load(p.parent/'economy.json')
    assert cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd' and cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for f in m['files']: assert sha(p/f['path'])==f['sha256'],f['path']
    assert eco['journal_sha256']==sha(p/'journal.bin')
    quotes={};orders={};intents={};events=C.defaultdict(list);sales=C.Counter();commits=[];counts=C.Counter()
    for k,w in frames(p/'journal.bin'):
        counts[k]+=1
        if k==4:
            q=w.nums(7);w.opt(w.u);assert w.i==len(w.b);quotes[q[0]]=q
        elif k==5: commits.append(w.u())
        elif k==3:
            cid,clock,ii,oo,tt,ee=command(w)
            for (key,),v in ii:
                assert v is not None and v[0][0]==key;intents[key]=v
            for (key,),v in oo:
                assert v is not None and v[0]==key;orders[key]=v
            for t,_,intent,order in tt:
                _,cmd,day,phase,seq,q,buyer,seller,prod,units,price,amount=t
                assert cmd==cid and (day,phase,seq)==clock and amount==units*price
                assert quotes[q][1:5]==(seller,prod,price,day)
                if intent is not None: sales[day,seller,prod]+=units
            for e in ee:
                cmd,day,phase,seq,intent,order,state,rev,qty,amount,reason=e
                assert cmd==cid and (day,phase,seq)==clock;events[day].append(e)
    assert commits==list(range(1,366))
    # Code ignores cancellation/replacement events in the reverse scan; later order state carries planned=0.
    residual=C.Counter();household_orders=C.Counter()
    for day,ee in events.items():
        seen=set()
        for e in ee:
            if e[6] in (0,1,2): household_orders[day,e[4]]+=1
        for e in reversed(ee):
            _,_,_,_,intent,order,state,rev,qty,amount,reason=e
            if state not in (0,1,2) or intent in seen:continue
            seen.add(intent)
            if reason!=11 and not(reason==0 and state==1):continue
            o=orders[order];q=quotes[o[2]]
            assert o[1]==intent and q[4]==day
            residual[day,q[1],q[2]]+=o[6]
    # Final intent snapshots cross-check original independent audit table.
    audit=list(csv.DictReader((p.parent/'audit/intents.csv').open()))
    for a in audit:
        v=intents[int(a['intent_id'])][0]
        assert (v[1],v[2],v[3],v[4],v[5],v[6],v[8],v[9],v[10],v[11])==tuple(int(a[k]) for k in ('actor_id','day','target','opening_credit','required','budget','fulfilled','purchased_units','spent','revision'))
    by_actor={(int(a['day']),int(a['actor_id'])):int(a['intent_id']) for a in audit if int(a['actor_id'])<=100}
    missing=C.Counter();days=[];factor_options={s:{1,2} for s in (109,110)}
    for day in range(1,366):
        d=load(p/f'day-{day}'/'day.json');targets={int(x['actor_id']):int(x['target_stock']) for x in d['next_day']['shops']}
        row={'day':day,'sales':{},'residual':{},'target':targets,'stock_no_order':0,'cash_no_order':0,'stock_total':0,'cash_total':0}
        for s in (109,110):
            total=sum(sales[i,s,1]+residual[i,s,1] for i in range(max(1,day-6),day+1));n=min(day,7)
            factor_options[s]={k for k in factor_options[s] if (total*k+n-1)//n==targets[s]}
            row['sales'][s]=sales[day,s,1];row['residual'][s]=residual[day,s,1]
        for sf in d['economy']['shortfalls']:
            reason=sf['reason'];a=int(sf['actor_id']);amount=int(sf['food']);kind={'STOCK_SHORTAGE':'stock','CASH_SHORTAGE':'cash'}.get(reason)
            if kind is None: missing['other:'+reason]+=amount;continue
            row[kind+'_total']+=amount
            iid=by_actor.get((day,a));assert iid is not None,(day,a)
            if not household_orders[day,iid]:row[kind+'_no_order']+=amount
        missing.update({k:row[k] for k in ('stock_no_order','cash_no_order','stock_total','cash_total')});days.append(row)
    return dict(seed=cfg['seed'],manifest_files=len(m['files']),journal_sha=eco['journal_sha256'],frames=sum(counts.values()),frame_counts=counts,audited_intents=len(audit),shop_inventory_day_candidates={s:sorted(v) for s,v in factor_options.items()},missing=missing,days=days)
if __name__=='__main__': print(json.dumps(analyze(pathlib.Path(sys.argv[1])),indent=2))
