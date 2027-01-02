"""Read-only B0 affordability comparison. No model execution."""
import collections as C, csv, hashlib, io, json, pathlib, subprocess, sys, tempfile, zipfile
sha=lambda b:hashlib.sha256(b).hexdigest()
def digest(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def load(p): return json.loads(p.read_text())
def rows(p): return list(csv.DictReader(io.StringIO(p.read_text())))
def analyze(zbytes,s):
    seed=s['seed']; assert sha(zbytes)==s['outer_zip_sha256']
    with tempfile.TemporaryDirectory() as t:
        root=pathlib.Path(t); name=f'B0-{seed}.tar.zst'
        with zipfile.ZipFile(io.BytesIO(zbytes)) as z: z.extract(name,root)
        bundle=root/name; assert digest(bundle)==s['raw_bundle_sha256']
        subprocess.run(['tar','--zstd','-xf',str(bundle),'-C',str(root)],check=True)
        mp,=root.rglob('manifest.json'); run=mp.parent; outer=run.parent; m=load(mp); cfg=load(run/'config.json')
        assert digest(mp)==s['manifest_sha256'] and len(m['files'])==1462 and m['last_committed_day']==m['last_exported_day']=='365'
        assert cfg['seed']==seed and cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd' and cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
        assert all(digest(run/f['path'])==f['sha256'] for f in m['files'])
        assert digest(run/'journal.bin')==s['journal_sha256'] and digest(outer/'economy.json')==s['stored_economy_sha256']
        audit=load(outer/'audit/audit.json'); assert audit['evidence_status']=='complete'
        assert all(digest(outer/'audit'/n)==v for n,v in audit['table_sha256'].items())
        assert not rows(outer/'audit/loans.csv') and not any(x['funding'] for x in load(outer/'economy.json')['circulation']['sector_cash'].values())
        persons={int(a['actor_id']):int(a['cash']) for a in cfg['actors'] if a['kind']=='person'}; assert set(persons)==set(range(1,101))
        aa={(int(r['day']),int(r['actor_id'])):r for r in rows(outer/'audit/actors.csv') if int(r['actor_id']) in persons}
        spend=C.Counter(); count=C.Counter()
        for r in rows(outer/'audit/intents.csv'):
            i=int(r['actor_id']); k=int(r['day']),i
            if i in persons: spend[k]+=int(r['spent']); count[k]+=1
        assert len(aa)==36500 and aa.keys()==count.keys() and set(count.values())=={1}
        first={}; price={}; cash={}; inc={}; transfers=C.Counter(); opening=persons.copy()
        for d in range(1,366):
            j=load(run/f'day-{d}/day.json'); pp={int(x['price']) for x in j['next_day']['prices'] if x['seller'] in ('109','110') and x['product_id']=='1'}
            assert pp=={11}; price[d]=pp.pop()
            for x in j['economy']['shortfalls']:
                if x['reason']=='CASH_SHORTAGE': first.setdefault(int(x['actor_id']),d)
            dr={int(r['actor_id']):r for r in rows(run/f'day-{d}/actors.csv') if r['kind']=='person'}; assert set(dr)==set(persons)
            for i,r in dr.items():
                k=d,i; a=aa[k]; v=int(r['cash']); assert v==int(a['cash'])
                w,div,tax=(int(a[x]) for x in ('gross_wages','gross_distributions','income_tax'))
                assert (w,div,tax)==tuple(int(r[x]) for x in ('wage_gross','distribution_gross','income_tax'))
                grant=v-opening[i]-w-div+tax+spend[k]; assert grant==7+(i>32) and int(a['food_need'])==2
                inc[k]=w+div-tax+grant; cash[k]=v; opening[i]=v; transfers[d]+=grant
        assert transfers=={int(r['day']):int(r['government_spending']) for r in rows(outer/'audit/daily.csv')}
        out={}
        for d in (180,240,300):
            eligible=[i for i in persons if first.get(i,366)>d]
            diffs=[sum(inc[x,i] for x in range(d-29,d+1))-30*price[d]-(cash[d,i]-cash[d-30,i]) for i in eligible]
            assert all(x<=0 for x in diffs)
            out[f'{d}/window/diagnostics']=[len(eligible),sum(x!=0 for x in diffs),sum(diffs),sum(x<=-11 for x in diffs)]
        for d,h in [(180,30),(180,90),(180,185),(240,30),(240,90),(300,30),(300,65)]:
            for rule in ('reserve14','trend30','income30'):
                n=[0,0,0,0]
                for i in persons:
                    if first.get(i,366)<=d: continue
                    p=price[d]; v=cash[d,i]; actual=first.get(i,366)<=d+h
                    if rule=='reserve14': pred=v<14*p
                    elif rule=='trend30': pred=30*v+h*min(0,v-cash[d-30,i])<30*p
                    else: pred=30*v+h*min(0,sum(inc[x,i] for x in range(d-29,d+1))-30*p)<30*p
                    n[0 if pred and actual else 1 if pred else 3 if actual else 2]+=1
                out[f'{d}/{h}/{rule}']=n
            # Required expenditure >= actual expenditure in this fixed-price fixture,
            # so income30 is at least as sensitive as trend30. Equal counts imply equal flags.
            assert out[f'{d}/{h}/income30'][0]>=out[f'{d}/{h}/trend30'][0]
            assert out[f'{d}/{h}/income30'][1]>=out[f'{d}/{h}/trend30'][1]
        return out
def main():
    totals=C.defaultdict(lambda:[0,0,0,0]); per={}
    for part in sorted(pathlib.Path(sys.argv[1]).glob('issue-78-historical-B0-*-part-*.zip')):
        with zipfile.ZipFile(part) as z:
            for s in json.loads(z.read('originals-verified.json'))['seeds']:
                seed=s['seed']; name=f'issue-78-B0-{seed}.zip'
                if name not in z.namelist(): continue
                assert seed not in per; per[seed]=analyze(z.read(name),s)
                for k,v in per[seed].items(): totals[k]=[a+b for a,b in zip(totals[k],v)]
                print(seed,'verified',flush=True)
    assert set(per)=={'1','7','17','42','101','2027','65537','104729','1000003','4294967291'}
    print(json.dumps({'totals':dict(totals),'per_seed':per},indent=2))
if __name__=='__main__': main()
