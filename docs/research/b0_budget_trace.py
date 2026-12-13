"""Read-only B0 audit and day snapshots; no model execution."""
import csv,json,hashlib,sys
from pathlib import Path
from collections import Counter,defaultdict

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def read(p): return json.loads(p.read_text())
def analyze(p):
    run=p/p.name; cfg=read(run/'config.json'); m=read(run/'manifest.json')
    assert cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd'
    assert cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for f in m['files']: assert sha(run/f['path'])==f['sha256'],f['path']
    assert read(p/'economy.json')['journal_sha256']==sha(run/'journal.bin')
    intents={}
    for r in csv.DictReader((p/'audit/intents.csv').open()):
        if int(r['actor_id'])<=100:
            key=(int(r['day']),int(r['actor_id'])); assert key not in intents,key; intents[key]=r
    prod={int(r['day']):int(r['production']) for r in csv.DictReader((p/'audit/products.csv').open()) if r['product_id']=='1'}
    assert len(prod)==365
    counts=Counter(); budgets=defaultdict(list); plans={}; differences=[]; target_gaps=[]
    for day in range(1,366):
        d=read(run/f'day-{day}'/'day.json'); n=d['next_day']
        assert {int(x['price']) for x in n['prices'] if x['seller'] in ('109','110') and x['product_id']=='1'}=={11}
        plans[day]=sum(int(x['planned_batches']) for x in n['plans'] if x['recipe']=='bread')
        target=sum(int(x['target_batches']) for x in n['plans'] if x['recipe']=='bread')
        if target!=plans[day]: target_gaps.append([day,target,plans[day]])
        if day>1 and prod[day]!=2*plans[day-1]: differences.append([day,2*plans[day-1],prod[day]])
        for sf in d['economy']['shortfalls']:
            r=intents[day,int(sf['actor_id'])]; reason=sf['reason']; assert day>1
            assert (r['opening_credit'],r['remaining'],r['spent'],sf['food'])==('0','2','0','2')
            b=int(r['budget'])-int(r['spent']); counts[reason,b>=11]+=1; budgets[reason].append(b)
    return dict(seed=cfg['seed'],manifest_files=len(m['files']),journal_sha=sha(run/'journal.bin'),counts={f'{k}:{aff}':v for (k,aff),v in counts.items()},budgets={k:[min(v),max(v)] for k,v in budgets.items()},planned_vs_actual=differences,target_vs_plan=target_gaps,day365_production=prod[365])
if __name__=='__main__': print(json.dumps(analyze(Path(sys.argv[1])),indent=2))
