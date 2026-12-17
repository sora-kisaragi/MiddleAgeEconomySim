"""Read-only B0 farm forecast and stale-order count. Python 3.11+, zstd, tar.
Usage: python b0_farm_forecast.py ZIP [ZIP ...]; emits one JSON per archive.
No simulation or acceptance changes. Only journal quote/order/settlement prefixes are decoded.
"""
import collections as C, csv, hashlib, json, pathlib, struct, subprocess, sys, tempfile, zipfile, zlib

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def load(p): return json.loads(p.read_text())
def u(b,i): return struct.unpack_from('<Q',b,i)[0]
def unpack(p, root):
    with zipfile.ZipFile(p) as z:
        members=z.namelist(); assert len(members)==2
        tarname=next(x for x in members if x.endswith('.tar.zst'))
        assert '/' not in tarname
        expected=z.read(next(x for x in members if x.endswith('.sha256'))).decode().split()[0]
        z.extract(tarname,root); t=root/tarname; assert sha(t)==expected
        subprocess.run(['tar','--zstd','-xf',str(t),'-C',str(root)],check=True)
    return next(root.rglob('config.json')).parent

def analyze(p):
    cfg=load(p/'config.json'); m=load(p/'manifest.json'); eco=load(p.parent/'economy.json')
    assert cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd'
    assert cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for f in m['files']: assert sha(p/f['path'])==f['sha256'],f['path']
    assert sha(p/'journal.bin')==eco['journal_sha256']
    farms={int(a['actor_id']) for a in cfg['actors'] if a['key'].startswith('b-farm-')}; assert len(farms)==4
    quotes={}; sales=C.Counter(); raw=C.Counter(); reasons=C.Counter(); farm_reasons=C.Counter(); commits=[]; counts=C.Counter()
    with (p/'journal.bin').open('rb') as f:
        assert f.read(13)==b'MAES-JOURNAL\x01'; n=0
        while h:=f.read(16):
            n+=1; size,crc,hcrc=struct.unpack('<QII',h)
            assert 9<=size<=16*1024*1024 and zlib.crc32(h[:12])==hcrc
            b=f.read(size); assert len(b)==size and zlib.crc32(b)==crc
            seq,k=struct.unpack_from('<QB',b); assert seq==n and k in range(1,7); counts[k]+=1
            if k==4:
                qid,seller,prod,price,day,version,channel=struct.unpack_from('<7Q',b,9); quotes[qid]=(seller,prod,price,day,version,channel)
            elif k==5: commits.append(u(b,9))
            elif k==3:
                tag,cid=struct.unpack_from('<2Q',b,9)
                if tag not in (8,11): continue
                i=25; length=u(b,i); i+=8+length+8 # request hash and expected state version
                day,phase,sequence,buyer=struct.unpack_from('<4Q',b,i); i+=32
                opt=u(b,i); assert opt in (0,1); i+=8+8*opt
                qid,qver,qty,cap,partial=struct.unpack_from('<5Q',b,i); i+=40
                if tag==11: i+=16
                rcid,status,reason,before,after,amount=struct.unpack_from('<6Q',b,i); i+=48; assert rcid==cid
                opt=u(b,i); assert opt in (0,1); i+=8+8*opt; filled=u(b,i)
                if tag==11: reasons[reason]+=1
                q=quotes.get(qid)
                if not q or q[0] not in farms or q[1]!=3: continue
                seller,prod,price,qday,version,channel=q
                if tag==11: farm_reasons[reason]+=1
                if filled:
                    assert qday==day and qver==version and amount==filled*price
                    (sales if tag==11 else raw)[day,seller]+=filled
    assert commits==list(range(1,366))
    grain={int(r['day']):r for r in csv.DictReader((p.parent/'audit/products.csv').open()) if r['product_id']=='3'}
    plan_rows=[]; inv_prev={a:0 for a in farms}; farm_day=[]
    for d in range(1,366):
        j=load(p/f'day-{d}'/'day.json'); plans={int(x['actor_id']):x for x in j['next_day']['plans'] if x['recipe']=='grain'}
        assert set(plans)==farms
        inv={int(r['actor_id']):int(r['quantity']) for r in csv.DictReader((p/f'day-{d}'/'inventory.csv').open()) if r['product_id']=='3' and int(r['actor_id']) in farms}
        actual={int(x['actor_id']):int(x['activity']) for x in j['economy']['operations'] if int(x['actor_id']) in farms}; assert set(actual)==farms
        assert sum(actual.values())==int(grain[d]['production'])
        assert sum(sales[d,a]+raw[d,a] for a in farms)==int(grain[d]['producer_units']), (d,grain[d])
        for a in sorted(farms):
            assert inv_prev[a]+actual[a]-sales[d,a]-raw[d,a]==inv[a],(d,a)
            nday=min(7,d); sold=sum(sales[i,a] for i in range(d-nday+1,d+1)); target=(sold+nday-1)//nday
            wanted=min(13,(max(0,target-inv[a])+1)//2)
            row={'seed':int(cfg['seed']),'day':d,'farm':a,'sold':sales[d,a],'raw_sold':raw[d,a],'actual':actual[a],'stock':inv[a],'sold_window':sold,'window_days':nday,'target_sale_only':target,'wanted_sale_only':wanted,'wanted':int(plans[a]['target_batches']),'planned':int(plans[a]['planned_batches'])}
            plan_rows.append(row)
        inv_prev=inv
    for d in range(1,366):
        rows=plan_rows[(d-1)*4:d*4]; farm_day.append({'day':d,'actual':sum(r['actual'] for r in rows),'next_planned':2*sum(r['planned'] for r in rows),'stock':sum(r['stock'] for r in rows)})
    return {'seed':int(cfg['seed']),'frames':sum(counts.values()),'manifest_files':len(m['files']),'order_reasons':dict(reasons),'farm_order_reasons':dict(farm_reasons),'row_count':len(plan_rows),'wanted_matches':sum(r['wanted']==r['wanted_sale_only'] for r in plan_rows),'planned_matches':sum(r['planned']==r['wanted_sale_only'] for r in plan_rows),'wanted_planned_matches':sum(r['wanted']==r['planned'] for r in plan_rows),'first_mismatch':next((r for r in plan_rows if r['wanted']!=r['wanted_sale_only']),None),'farm_rows':plan_rows,'farm_day':farm_day}

if __name__=='__main__':
    for arg in sys.argv[1:]:
        z=pathlib.Path(arg).resolve()
        with tempfile.TemporaryDirectory() as temp:
            result=analyze(unpack(z,pathlib.Path(temp))); result['zip_sha256']=sha(z); print(json.dumps(result,separators=(',',':')),flush=True)
