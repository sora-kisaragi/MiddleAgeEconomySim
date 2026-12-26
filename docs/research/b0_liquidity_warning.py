"""Read-only historical B0 warning indicators; no simulation or fitted predictor."""
import collections as C
import csv, hashlib, json, pathlib, subprocess, sys, tempfile, zipfile

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f, 'sha256').hexdigest()
def load(p): return json.loads(p.read_text())
def rows(p):
    with p.open(newline='') as f: return list(csv.DictReader(f))

def analyze(root, r):
    seed=r['seed']; z=root/f'issue-78-B0-{seed}.zip'; assert sha(z)==r['outer_zip_sha256']
    with tempfile.TemporaryDirectory() as t:
        tmp=pathlib.Path(t); name=f'B0-{seed}.tar.zst'
        with zipfile.ZipFile(z) as f: f.extract(name,tmp)
        bundle=tmp/name; assert sha(bundle)==r['raw_bundle_sha256']
        subprocess.run(['tar','--zstd','-xf',str(bundle),'-C',str(tmp)],check=True)
        manifest,=tmp.rglob('manifest.json'); run=manifest.parent; outer=run.parent
        assert sha(manifest)==r['manifest_sha256']; m=load(manifest); cfg=load(run/'config.json')
        assert cfg['seed']==seed and cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd'
        assert cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
        assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
        assert len(m['files'])==1462
        for f in m['files']: assert sha(run/f['path'])==f['sha256'], f['path']
        assert sha(run/'journal.bin')==r['journal_sha256'] and sha(outer/'economy.json')==r['stored_economy_sha256']
        a=load(outer/'audit/audit.json'); assert sha(outer/'audit/audit.json')==r['audit_sha256'] and a['evidence_status']=='complete'
        for name,digest in a['table_sha256'].items(): assert sha(outer/'audit'/name)==digest
        assert load(outer/'economy.json')['economic_status']=='failed'
        actor={(int(x['day']),int(x['actor_id'])):x for x in rows(outer/'audit/actors.csv') if int(x['actor_id'])<=100}
        assert len(actor)==36500
        reason={}; price={}; first={}; nextlabor={}
        for d in range(1,366):
            j=load(run/f'day-{d}/day.json')
            for x in j['economy']['shortfalls']:
                i=int(x['actor_id']); reason[d,i]=x['reason']
                if x['reason']=='CASH_SHORTAGE': first.setdefault(i,d)
            pp={int(x['price']) for x in j['next_day']['prices'] if x['seller'] in ('109','110') and x['product_id']=='1'}; assert pp=={11}; price[d]=11
            for x in rows(run/f'day-{d}/actors.csv'):
                if x['kind']=='person': nextlabor[d,int(x['actor_id'])]=int(x['next_labor'])
        assert len(nextlabor)==36500
        out={}; transition=C.Counter()
        for d in (91,180,210,240,275,335):
            for h in sorted({30,365-d}):
                for k in (7,14,30):
                    for mode in ('cash','cash_and_decline'):
                        c=C.Counter()
                        for i in range(1,101):
                            onset=first.get(i,366)
                            if onset<=d: continue
                            now=int(actor[d,i]['cash']); prev=int(actor[d-30,i]['cash']); low=now<k*price[d]
                            flag=low and (mode=='cash' or now<prev)
                            event=d<onset<=d+h and onset<=365
                            c[('T' if flag==event else 'F')+('P' if flag else 'N')]+=1
                        out[f'{d}/{h}/{k}/{mode}']=dict(c)
        for d in range(1,365):
            for i in range(1,101):
                r0=reason.get((d,i),'FULL'); r1=reason.get((d+1,i),'FULL'); cap=nextlabor[d,i]; w=int(actor[d+1,i]['gross_wages'])
                transition[(r0,cap,'persons')]+=1; transition[(r0,cap,'next_wage_positive')]+=int(w>0); transition[(r0,cap,'next_wage_sum')]+=w
                transition[(r0,cap,'next_cash_short')]+=int(r1=='CASH_SHORTAGE'); transition[(r0,cap,'next_stock_short')]+=int(r1=='STOCK_SHORTAGE')
        return dict(seed=seed,warnings=out,transition={'/'.join(map(str,k)):v for k,v in transition.items()},shortfalls=dict(C.Counter(reason.values())),first=min(first.values(),default=None))

if __name__=='__main__':
    root=pathlib.Path(sys.argv[1]); rr=load(root/'originals-verified.json')['seeds']; assert len(rr)==10
    for r in rr: print(json.dumps(analyze(root,r),separators=(',',':')),flush=True)
