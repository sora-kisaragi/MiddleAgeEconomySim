"""T calibration only: diagnostic + manifest-covered daily CSV; no audit-table claim."""
import collections as C
import json, pathlib, sys
from household_cash_bridge import sha, load, rows

def analyze(root):
    root=pathlib.Path(root); p,=root.rglob('manifest.json'); run=p.parent
    m=load(p); cfg=load(run/'config.json'); diag,=root.rglob('diagnostic.json'); d=load(diag)
    s=diag.parent/'settings.json'; settings=load(s); cap=load(diag.parent/'merchant-capacity.json')
    assert sha(s)==cfg['source_config_sha256']==d['source_config_sha256']=='b0c61d5b4099f8ba43e4ad69d0b59fdc527972f69a59f6c18e6e2152746e60ed'
    assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
    assert sha(p)==d['manifest_sha256'] and sha(run/'journal.bin')==d['journal_sha256']==cap['journal_sha256']
    for f in m['files']: assert sha(run/f['path'])==f['sha256'], f['path']
    assert cap['passed'] and cap['merchant_days']==730 and cap['design_violation_merchant_days']==0
    assert int(settings['life']['labor_base'])==8 and int(settings['life']['labor_min'])==4
    assert int(settings['market']['merchant_units_per_labor'])==4
    circ=d['circulation']; exp=circ['recurring_flows']; assert not any(circ[k] for k in ('funding_events','outstanding_loans','past_due_loans','missing_support'))
    persons={x['actor_id'] for x in cfg['actors'] if x['kind']=='person'}
    owners={x['owner'] for x in cfg['actors'] if x['kind']=='business' and x['owner'] is not None}
    assert len(persons)==100 and len(owners)==12 and owners<=persons
    daily={day:{x['actor_id']:x for x in rows(run/f'day-{day}'/'actors.csv') if x['actor_id'] in persons} for day in range(1,366)}
    assert all(x.keys()==persons for x in daily.values())
    assert settings['fiscal']['daily_support_per_person']=='7' and settings['fiscal']['daily_support_topup_count']=='0'
    groups={g:C.Counter() for g in ('owner','nonowner')}; individual=[]
    for person in sorted(persons,key=int):
        opening=int(daily[275][person]['cash']); closing=int(daily[365][person]['cash']); gross=tax=0; out=C.Counter()
        for day in range(1,366):
            x=daily[day][person]; w,div,t=(int(x[k]) for k in ('wage_gross','distribution_gross','income_tax')); gross+=w+div; tax+=t
            assert tax==gross*int(cfg['tax_bps'])//10000,(person,day)
            if day<276:continue
            delta=int(x['cash'])-int(daily[day-1][person]['cash']); implied=w+div-t+7-delta
            assert implied>=0,(person,day)
            out.update(wage=w,distribution=div,tax=t,support_assumed=7,implied_living_spend=implied,net_cash=delta)
        assert out['net_cash']==closing-opening
        out.update(opening=opening,closing=closing,persons=1,loss_count=int(closing<opening))
        g='owner' if person in owners else 'nonowner'; groups[g].update(out); individual.append(dict(actor=person,group=g,**out))
    total=groups['owner'].copy();total.update(groups['nonowner'])
    for key,k in [('wage','household_wages'),('distribution','household_distributions'),('tax','household_tax'),('support_assumed','household_support'),('implied_living_spend','household_living_spend')]: assert total[key]==int(exp[k]),key
    assert total['net_cash']==int(circ['sector_cash']['households']['closing_cash'])-int(circ['sector_cash']['households']['opening_cash'])
    return dict(seed=cfg['seed'],config=cfg['source_config_sha256'],build=cfg['code_revision'],manifest_sha=sha(p),files=len(m['files']),journal_sha=d['journal_sha256'],groups=groups,individual=individual,government_tax=int(exp['government_tax']),government_spending=int(exp['government_spending']),stage_operating_cash=circ['stage_operating_cash'],capacity=cap,checks=circ['checks'])
if __name__=='__main__': print(json.dumps(analyze(sys.argv[1]),separators=(',',':')))
