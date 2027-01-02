"""Read-only seller priority trace; Python 3.11+, tar/zstd. Run: python b0_seller_priority.py originals-verified.json ZIP...
Reconstruct farm wheat stocks at phase 5 from opening inventory, completed primary production and settled wheat sales. No C++ rerun; fixed-volume replay is conditional, not a dynamic intervention.
"""
import collections as C, csv, hashlib, json, pathlib, struct, subprocess, sys, tempfile, zipfile, zlib

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def load(p): return json.loads(p.read_text())
def u(b,i): return struct.unpack_from('<Q',b,i)[0]
def allocate(stock, order, qty):
    out={a:0 for a in order}
    for a in order:
        out[a]=min(stock[a],qty); qty-=out[a]
    assert qty==0
    return out

def analyze(z, meta, root):
    assert sha(z)==meta['outer_zip_sha256']
    with zipfile.ZipFile(z) as f:
        names=f.namelist(); assert len(names)==2
        name=next(n for n in names if n.endswith('.tar.zst')); assert '/' not in name
        f.extract(name,root); raw=root/name
        assert sha(raw)==meta['raw_bundle_sha256']==f.read(next(n for n in names if n.endswith('.sha256'))).decode().split()[0]
    subprocess.run(['tar','--zstd','-xf',str(raw),'-C',str(root)],check=True)
    p=next(root.rglob('config.json')).parent; cfg=load(p/'config.json'); m=load(p/'manifest.json')
    assert cfg['seed']==meta['seed'] and cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd'
    assert cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    assert sha(p/'manifest.json')==meta['manifest_sha256'] and sha(p/'journal.bin')==meta['journal_sha256']
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for x in m['files']: assert sha(p/x['path'])==x['sha256']
    farms=sorted(int(a['actor_id']) for a in cfg['actors'] if a['key'].startswith('b-farm-'))
    bakeries={int(a['actor_id']) for a in cfg['actors'] if a['key'].startswith('b-bakery-')}
    assert len(farms)==4 and len(bakeries)==2
    quotes={}; daily_quotes=C.defaultdict(list); sales=C.defaultdict(list); commits=[]; frames=0
    with (p/'journal.bin').open('rb') as f:
        assert f.read(13)==b'MAES-JOURNAL\x01'
        while h:=f.read(16):
            size,crc,hcrc=struct.unpack('<QII',h); frames+=1
            assert 9<=size<=16*1024*1024 and zlib.crc32(h[:12])==hcrc
            b=f.read(size); assert len(b)==size and zlib.crc32(b)==crc
            seq,k=struct.unpack_from('<QB',b); assert seq==frames and k in range(1,7)
            if k==4:
                qid,seller,prod,price,day,version,channel=struct.unpack_from('<7Q',b,9)
                quotes[qid]=(seller,prod,price,day,version,channel)
                if seller in farms and prod==3: daily_quotes[day].append((qid,seller,price,channel,seq))
            elif k==5: commits.append(u(b,9))
            elif k==3:
                tag,cid=struct.unpack_from('<2Q',b,9)
                if tag not in (8,11): continue
                i=25; i+=8+u(b,i)+8
                day,phase,sequence,buyer=struct.unpack_from('<4Q',b,i); i+=32
                opt=u(b,i); assert opt in (0,1); i+=8+8*opt
                qid,qver,qty,cap,partial=struct.unpack_from('<5Q',b,i); i+=40
                if tag==11: i+=16
                rcid,status,reason,before,after,amount=struct.unpack_from('<6Q',b,i); i+=48; assert rcid==cid
                opt=u(b,i); assert opt in (0,1); i+=8+8*opt; filled=u(b,i)
                q=quotes.get(qid)
                if q and q[0] in farms and q[1]==3 and filled:
                    seller,prod,price,qday,version,channel=q
                    assert qday==day and qver==version and amount==filled*price
                    sales[day].append((seq,phase,sequence,buyer,seller,qid,filled,tag,channel))
    assert commits==list(range(1,366))
    grain={int(r['day']):r for r in csv.DictReader((p.parent/'audit/products.csv').open()) if r['product_id']=='3'}
    # Opening inventory from config (zero farm wheat in old B0); fail if incompatible schema/value.
    initial=cfg['initial_inventory']; opening={a:0 for a in farms}
    for row in initial:
        a=int(row['actor_id']); prod=int(row['product_id']);
        if a in farms and prod==3: opening[a]+=int(row['quantity'])
    counts=C.Counter(); rank_orders=C.Counter(); channels=C.Counter(); actual_total=C.Counter(); reversed_total=C.Counter(); examples=[]
    for day in range(1,366):
        j=load(p/f'day-{day}'/'day.json')
        actual={int(x['actor_id']):int(x['activity']) for x in j['economy']['operations'] if int(x['actor_id']) in farms}
        close={int(r['actor_id']):int(r['quantity']) for r in csv.DictReader((p/f'day-{day}'/'inventory.csv').open()) if r['product_id']=='3' and int(r['actor_id']) in farms}
        stock={a:opening[a]+actual[a] for a in farms}; start=stock.copy(); realized={a:0 for a in farms}
        qs=daily_quotes[day]; used_channels={x[-1] for x in sales[day]}; assert len(used_channels)==1
        qs=[q for q in qs if q[3] in used_channels]; assert len(qs)==4 and {q[1] for q in qs}==set(farms)
        order=[q[1] for q in sorted(qs,key=lambda q:(q[2],q[0]))]; rank_orders[','.join(map(str,order))]+=1
        assert len({q[2] for q in qs})==1
        published={q[0]:q[4] for q in qs}
        for seq,phase,t,buyer,seller,qid,filled,tag,channel in sales[day]:
            counts['sales']+=1; channels[channel]+=1
            assert max(published.values())<seq and qid in published
            assert buyer in bakeries and phase==5 and tag==11, (day,buyer,phase,tag)
            assert stock[seller]>=filled
            lower=[a for a in order[:order.index(seller)] if stock[a]>0]
            if lower:
                counts['bypass']+=1
                if len(examples)<5: examples.append([day,seq,buyer,seller,lower,stock.copy()])
            stock[seller]-=filled; realized[seller]+=filled
        assert stock==close and sum(realized.values())==int(grain[day]['producer_units'])
        assert sum(actual.values())==int(grain[day]['production'])
        total=sum(realized.values()); expected=allocate(start,order,total)
        counts['daily_match']+=realized==expected; counts['days']+=1
        rev=allocate(start,list(reversed(order)),total)
        counts['reverse_changes_distribution']+=rev!=realized
        counts['unused_stock_days']+=sum(close.values())>0
        actual_total.update(realized); reversed_total.update(rev); opening=close
    return dict(seed=int(cfg['seed']),frames=frames,manifest_files=len(m['files']),counts=dict(counts),rank_orders=dict(rank_orders),channels=dict(channels),actual_total=dict(actual_total),reverse_fixed_stock_total=dict(reversed_total),bypass_examples=examples)

if __name__=='__main__':
    metadata={int(x['seed']):x for x in load(pathlib.Path(sys.argv[1]))['seeds']}
    for name in sys.argv[2:]:
        z=pathlib.Path(name).resolve(); seed=int(z.stem.split('-')[-1])
        with tempfile.TemporaryDirectory() as d: print(json.dumps(analyze(z,metadata[seed],pathlib.Path(d)),sort_keys=True),flush=True)
