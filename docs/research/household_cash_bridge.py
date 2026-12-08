"""Read-only research: extracted, SHA-verified Q/B0 artifacts, not acceptance checker."""
import collections as C
import csv, hashlib, json, pathlib, sys

def sha(path):
    with path.open('rb') as f: return hashlib.file_digest(f, 'sha256').hexdigest()
def load(path): return json.loads(path.read_text())
def rows(path):
    with path.open(newline='') as f: return list(csv.DictReader(f))
def analyze(root):
    root=pathlib.Path(root)
    manifest,=root.rglob('manifest.json'); run=manifest.parent
    m=load(manifest); cfg=load(run/'config.json'); audit,=root.rglob('audit.json'); a=load(audit)
    result_path=list(root.rglob('economy.json')) or list(root.rglob('diagnostic.json'))
    result=load(result_path[0]); circ=result['circulation']; expected=circ['recurring_flows']
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    for f in m['files']: assert sha(run/f['path'])==f['sha256'], f['path']
    assert a['evidence_status']=='complete' and a['last_committed_day']=='365'
    for name, digest in a['table_sha256'].items(): assert sha(audit.parent/name)==digest, name
    assert a['journal_sha256']==result['journal_sha256']==sha(run/'journal.bin')
    assert cfg['source_config_sha256']==a['source_config_sha256']==result['source_config_sha256']
    persons={x['actor_id'] for x in cfg['actors'] if x['kind']=='person'}
    owners={x['owner'] for x in cfg['actors'] if x['kind']=='business' and x['owner'] is not None}
    assert len(persons)==100 and len(owners)==12 and owners<=persons
    assert not rows(audit.parent/'loans.csv')
    assert not any(x['funding'] for x in circ['sector_cash'].values())
    r={(int(x['day']),x['actor_id']):x for x in rows(audit.parent/'actors.csv') if x['actor_id'] in persons}
    intents=C.Counter(); counts=C.Counter()
    for x in rows(audit.parent/'intents.csv'):
        if x['actor_id'] in persons:
            key=(int(x['day']),x['actor_id']); intents[key]+=int(x['spent']); counts[key]+=1
    assert len(r)==36500 and len(counts)==36500 and set(counts.values())=={1} and r.keys()==counts.keys()
    groups={g:C.Counter() for g in ('owner','nonowner')}; individual=[]; daily=C.Counter()
    bps=int(cfg['tax_bps']); old=cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    assert old or cfg['source_config_sha256']=='4ece7e19766639c7c8e8ff0cb0d9961af447d65e4dfdfa15c33956c9827e3145'
    for person in persons:
        gross=tax=0
        for day in range(1,366):
            x=r[day,person]; gross+=int(x['gross_wages'])+int(x['gross_distributions']); tax+=int(x['income_tax'])
            assert tax==gross*bps//10000, (day,person)
    for person in sorted(persons,key=int):
        opening=int(r[275,person]['cash']); closing=int(r[365,person]['cash']); out=C.Counter()
        for day in range(276,366):
            x=r[day,person]; prev=int(r[day-1,person]['cash']); cash=int(x['cash']);
            w,d,t=(int(x[k]) for k in ('gross_wages','gross_distributions','income_tax')); food=intents[day,person]
            residual=cash-prev-w-d+t+food
            assert residual==7+int(old and int(person)>32), (day,person,residual)
            out.update(wage=w,distribution=d,tax=t,food=food,residual=residual,net_cash=cash-prev,days_residual_negative=int(residual<0))
            daily[day]+=residual
        assert out['net_cash']==closing-opening
        out.update(opening=opening,closing=closing,persons=1,loss_count=int(closing<opening))
        group='owner' if person in owners else 'nonowner'; groups[group].update(out)
        individual.append(dict(actor=person,group=group,**out))
    total=groups['owner'].copy();total.update(groups['nonowner'])
    for key,k in [('wage','household_wages'),('distribution','household_distributions'),('tax','household_tax'),('food','household_living_spend'),('residual','household_support')]: assert total[key]==int(expected[k]),key
    for x in rows(audit.parent/'daily.csv'):
        day=int(x['day'])
        if day>=276: assert daily[day]==int(x['government_spending']), day
    assert total['net_cash']==int(circ['sector_cash']['households']['closing_cash'])-int(circ['sector_cash']['households']['opening_cash'])
    return dict(seed=cfg['seed'],build=cfg['code_revision'],config=cfg['source_config_sha256'],manifest_sha=sha(manifest),journal_sha=a['journal_sha256'],files=len(m['files']),status=result.get('economic_status','calibration'),groups=groups,individual=individual,government_tax=int(expected['government_tax']),government_spending=int(expected['government_spending']))

if __name__=='__main__':
    for arg in sys.argv[1:]: print(json.dumps(analyze(arg),separators=(',',':')))
