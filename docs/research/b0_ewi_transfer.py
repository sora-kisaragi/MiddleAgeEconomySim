"""Read-only retrospective warning transfer; no simulation or threshold fitting."""
import csv, hashlib, json, pathlib, subprocess, sys, tempfile, zipfile
from collections import Counter

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def load(p): return json.loads(p.read_text())

def analyze(z, expected=None):
    with tempfile.TemporaryDirectory() as t:
        tmp=pathlib.Path(t)
        with zipfile.ZipFile(z) as f:
            name,=[n for n in f.namelist() if n.endswith('.tar.zst')]
            check,=[n for n in f.namelist() if n.endswith('.sha256')]
            digest=f.read(check).decode().split()[0]
            f.extract(name,tmp)
        assert sha(tmp/name)==digest
        if expected:
            assert sha(z)==expected['outer_zip_sha256'] and digest==expected['raw_bundle_sha256']
        subprocess.run(['tar','--zstd','-xf',str(tmp/name),'-C',str(tmp)],check=True)
        manifest,=tmp.rglob('manifest.json'); run=manifest.parent; m=load(manifest); cfg=load(run/'config.json')
        assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
        assert len(m['files'])==1462
        for f in m['files']: assert sha(run/f['path'])==f['sha256']
        if expected:
            assert sha(manifest)==expected['manifest_sha256'] and cfg['seed']==expected['seed']
            assert cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd'
            assert cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
            assert sha(run/'journal.bin')==expected['journal_sha256']
            assert sha(run.parent/'economy.json')==expected['stored_economy_sha256']
        else:
            assert cfg['source_config_sha256'] in ('48874a39a600987a72a30ae9a202dbab7a3b0ae3c58d3c55c96ba7fbc0c304e7','7d6eb0375f8d1474876de69aa797ccbb5100f9e109f0873ae584ed114ea93f6a')
            diag=load(run.parent/'diagnostic.json'); assert sha(manifest)==diag['manifest_sha256'] and sha(run/'journal.bin')==diag['journal_sha256']
        first={}; cash={}; prices={}
        for d in range(1,366):
            j=load(run/f'day-{d}/day.json')
            for x in j['economy']['shortfalls']:
                if x['reason']=='CASH_SHORTAGE': first.setdefault(int(x['actor_id']),d)
            if d not in (180,240): continue
            pp={int(x['price']) for x in j['next_day']['prices'] if x['seller'] in ('109','110') and x['product_id']=='1'}
            assert len(pp)==1; prices[d]=pp.pop(); assert prices[d]>0
            with (run/f'day-{d}/actors.csv').open(newline='') as f:
                cash[d]={int(x['actor_id']):int(x['cash']) for x in csv.DictReader(f) if x['kind']=='person'}
            assert set(cash[d])==set(range(1,101))
        result={}
        for d,h,k in ((180,185,14),(180,30,14),(240,30,7),(240,30,14)):
            c=Counter(); leads=[]
            for i,v in cash[d].items():
                onset=first.get(i,366)
                if onset<=d: continue
                event=onset<=d+h; flag=v<k*prices[d]
                c[('T' if flag==event else 'F')+('P' if flag else 'N')]+=1
                if event and flag: leads.append(onset-d)
            result[f'{d}/{h}/{k}']={**{x:c[x] for x in ('TP','FP','TN','FN')},'lead_range':[min(leads),max(leads)] if leads else None}
        return {'seed':cfg['seed'],'config':cfg['source_config_sha256'],'build':cfg['code_revision'],'outer_sha':sha(z),'manifest_sha':sha(manifest),'prices':prices,'ever_cash_short':len(first),'matrix':result}

if __name__=='__main__':
    root=pathlib.Path(sys.argv[1]); expected=load(root/'originals-verified.json')['seeds']; assert len(expected)==10
    for e in expected: print(json.dumps(analyze(root/f"issue-78-B0-{e['seed']}.zip",e)),flush=True)
    for p in sys.argv[2:]: print(json.dumps(analyze(pathlib.Path(p))),flush=True)
