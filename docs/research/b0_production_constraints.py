"""Read-only frozen B0 journal constraints, focused on bakery plan gaps.
Usage: python b0_production_constraints.py extracted/B0-SEED-365/B0-SEED-365
Frozen wire v1; only command prefix and state deltas needed here, not full replay.
"""
import collections as C, csv, hashlib, json, pathlib, struct, sys, zlib

def read(p): return json.loads(p.read_text())
def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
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
    def delta(self,n,f): return self.rows(lambda:(self.nums(n),self.opt(f)))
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
def cmd_prefix(w):
    tag,cid=w.nums(2); w.blob(); w.u(); clock=w.nums(3); actor=w.u(); w.opt(w.u)
    fixed={4:3,5:4,6:0,7:0,9:3,10:4,12:1,14:3,15:2,17:0,18:3,19:1}
    production=None
    if tag in fixed: w.skip(fixed[tag])
    elif tag==1: w.u(); w.rows(lambda:w.skip(2)); w.opt(lambda:w.skip(3))
    elif tag==2: w.blob(); w.u()
    elif tag==3: w.skip(3); w.opt(w.u); w.u()
    elif tag in (8,11): w.skip(5+(2 if tag==11 else 0))
    elif tag==13: w.u(); w.rows(lambda:w.skip(2))
    elif tag==16: w.u(); w.rows(lambda:w.skip(4))
    elif tag==20: production=(w.blob().decode(),*w.nums(2),w.rows(w.u))
    elif tag==21: w.rows(lambda:w.skip(2))
    else: raise ValueError(tag)
    result=w.nums(6); assert result[0]==cid
    w.opt(w.u); w.u(); w.opt(w.u); w.opt(w.u); w.u()
    return tag,cid,clock,actor,production,result

def analyze(p):
    cfg=read(p/'config.json'); m=read(p/'manifest.json'); eco=read(p.parent/'economy.json')
    assert cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd'
    assert cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for f in m['files']: assert sha(p/f['path'])==f['sha256'],f['path']
    assert sha(p/'journal.bin')==eco['journal_sha256']
    bakery={int(x['actor_id']):int(x['account_id']) for x in cfg['actors'] if x['key'].startswith('b-bakery-')}
    upstream={int(x['actor_id']):int(x['product_id']) for x in cfg['actors'] if x['key'].startswith(('b-farm-','b-forest-'))}
    assert len(bakery)==2
    daydata={d:read(p/f'day-{d}'/'day.json') for d in range(1,366)}
    totals={int(r['day']):int(r['production']) for r in csv.DictReader((p.parent/'audit/products.csv').open()) if r['product_id']=='1'}
    plans={}; actual={}; gaps={}; day_gaps=0
    for day in range(2,366):
        pp={int(x['actor_id']):int(x['planned_batches']) for x in daydata[day-1]['next_day']['plans'] if x['recipe']=='bread'}
        aa={int(x['actor_id']):int(x['activity']) for x in daydata[day]['economy']['operations'] if int(x['actor_id']) in bakery}
        assert pp.keys()==aa.keys()==bakery.keys() and sum(aa.values())==totals[day]
        day_gaps+=sum(pp.values())*2!=totals[day]
        for a in bakery:
            key=day,a; plans[key]=pp[a]; actual[key]=aa[a]
            if pp[a]*2!=aa[a]: gaps[key]={'day':day,'actor':a,'planned_batches':pp[a],'actual_units':aa[a]}
    cash={int(a['account_id']):int(a['cash']) for a in cfg['actors']}
    goods={}; tools={}; obtained={}; labor={}; counts=C.Counter(); commits=[]
    # Old B0 configuration has no initial bulk goods. Initial tools are in config.
    assert cfg['initial_inventory']==[]
    for x in cfg['initial_tools']:
        t=tuple(int(x[k]) for k in ('tool_id','owner','product_id','initial_durability','remaining_durability','book_value','state'))
        tools[t[0]]=t; obtained[t[0]]=0
    def snap(day,a):
        slots=sum(v[4] for (d,worker,employer),v in labor.items() if d==day and employer==a)
        usable=sum(v[4] for tid,v in tools.items() if v[1]==a and v[2]==2 and v[6]!=2 and obtained[tid]<day)
        # Frozen bread: 2 wheat, 1 wood, 2 output; 2 manual / 1 assisted labor; wear 1.
        assist=min(slots,usable); labor_cap=assist+(slots-assist)//2
        return {'cash':cash[bakery[a]],'wheat':goods.get((a,3),0),'wood':goods.get((a,4),0),'slots':slots,'usable_tool_batches':usable,'labor_cap':labor_cap, 'upstream_stock':{str(b):goods.get((b,prod),0) for b,prod in upstream.items()}}
    def apply(mapping,key,v):
        if v is None: mapping.pop(key,None)
        else: mapping[key]=v
    for k,w in frames(p/'journal.bin'):
        counts[k]+=1
        if k==5: commits.append(w.u())
        if k!=3: continue
        tag,cid,(day,phase,seq),a,production,result=cmd_prefix(w); key=day,a
        if key in gaps and phase==5 and 'pre_procurement' not in gaps[key]: gaps[key]['pre_procurement']=snap(day,a)
        if key in gaps and phase==6 and tag==20:
            assert production[0]=='bread' and result[1]==0 and 'pre_production' not in gaps[key]
            g=gaps[key]; g['pre_production']=snap(day,a); g['production_command']={'id':cid,'sequence':seq,'batches':production[1],'labor':production[2],'tools':production[3]}
            assert production[1]*2==actual[key]
        for (account,),v in w.delta(1,w.u): apply(cash,account,v)
        for key2,v in w.delta(2,w.u): apply(goods,key2,v)
        for (tid,),v in w.delta(1,lambda:w.nums(7)):
            if v is not None and (tid not in tools or tools[tid][1]!=v[1]): obtained[tid]=day
            apply(tools,tid,v)
        w.delta(1,lambda:w.skip(17)) # loan delta
        for key2,v in w.delta(3,lambda:w.nums(8)):
            if key2[0]==day: apply(labor,key2,v)
        # retain only current labor day; slots from previous days cannot contribute
        if len(labor)>1000: labor={k:v for k,v in labor.items() if k[0]==day}
    assert commits==list(range(1,366))
    for g in gaps.values():
        s=g.get('pre_production'); assert s is not None, g
        cap=min(g['planned_batches'],26,s['wheat']//2,s['wood'],s['labor_cap'])
        g['reconstructed_batches']=cap
        assert cap*2==g['actual_units'],g
        g['binding_caps']=[k for k,v in [('wheat',s['wheat']//2),('wood',s['wood']),('labor_and_tools',s['labor_cap'])] if v==cap]
        d=g['day']; a=g['actor']; prev=daydata[d-1]; cur=daydata[d]
        need=sum(plans[d,b] for b in bakery)
        ids={recipe:{int(x['actor_id']) for x in prev['next_day']['plans'] if x['recipe']==recipe} for recipe in ('grain','wood')}
        inv=list(csv.DictReader((p/f'day-{d-1}'/'inventory.csv').open()))
        g['upstream']={}
        for recipe,prod,required in [('grain',3,2*need),('wood',4,need)]:
            pp=sum(int(x['planned_batches'])*2 for x in prev['next_day']['plans'] if x['recipe']==recipe)
            aa=sum(int(x['activity']) for x in cur['economy']['operations'] if int(x['actor_id']) in ids[recipe])
            opening=sum(int(r['quantity']) for r in inv if int(r['product_id'])==prod and int(r['actor_id']) in (ids[recipe]|bakery.keys()))
            g['upstream'][recipe]={'planned_units':pp,'actual_units':aa,'opening_chain_stock':opening,'bakery_requirement':required}
        order={b:min(int(x['sequence']) for x in cur['decisions'] if int(x['phase'])==5 and int(x['actor_id'])==b) for b in bakery}
        g['procurement_order']=sorted(order,key=order.get)
    return dict(seed=cfg['seed'],manifest_files=len(m['files']),journal_sha=eco['journal_sha256'],frames=sum(counts.values()),day_gaps=day_gaps,actor_days=len(plans),actor_gaps=list(gaps.values()))
if __name__=='__main__': print(json.dumps(analyze(pathlib.Path(sys.argv[1])),indent=2))
