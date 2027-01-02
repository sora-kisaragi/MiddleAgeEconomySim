"""Research-only: verify historical B0 archives; fiscal and affordability decomposition."""
import collections as C, csv, hashlib, json, pathlib, subprocess, tempfile, zipfile, sys

def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def load(p): return json.loads(p.read_text())
def rows(p):
    with p.open(newline='') as f: return list(csv.DictReader(f))
def analyze(root,record):
    seed=record['seed']; z=root/f'issue-78-B0-{seed}.zip'
    assert sha(z)==record['outer_zip_sha256']
    with tempfile.TemporaryDirectory() as t:
        tmp=pathlib.Path(t)
        with zipfile.ZipFile(z) as f:
            name=f'B0-{seed}.tar.zst'; f.extract(name,tmp)
        bundle=tmp/name; assert sha(bundle)==record['raw_bundle_sha256']
        subprocess.run(['tar','--zstd','-xf',str(bundle),'-C',str(tmp)],check=True)
        manifest,=tmp.rglob('manifest.json'); run=manifest.parent; outer=run.parent
        assert sha(manifest)==record['manifest_sha256']
        m=load(manifest); cfg=load(run/'config.json'); a=load(outer/'audit/audit.json'); result=load(outer/'economy.json')
        assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
        assert cfg['seed']==seed and cfg['code_revision']=='642179102440cce7bc92cc82355875de763ecefd' and cfg['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237' and cfg['rng_version']=='personality-sha256-v1'
        assert len(m['files'])==1462
        for f in m['files']: assert sha(run/f['path'])==f['sha256'], f['path']
        assert sha(outer/'economy.json')==record['stored_economy_sha256'] and sha(run/'journal.bin')==record['journal_sha256']
        assert a['evidence_status']=='complete'
        for name,digest in a['table_sha256'].items(): assert sha(outer/'audit'/name)==digest
        persons={int(x['actor_id']):int(x['cash']) for x in cfg['actors'] if x['kind']=='person'}
        owners={int(x['owner']) for x in cfg['actors'] if x['kind']=='business' and x['owner'] is not None}
        assert set(persons)==set(range(1,101)) and len(owners)==12 and not rows(outer/'audit/loans.csv')
        assert not any(x['funding'] for x in result['circulation']['sector_cash'].values())
        actor={(int(x['day']),int(x['actor_id'])):x for x in rows(outer/'audit/actors.csv') if int(x['actor_id']) in persons}
        intents=C.Counter(); counts=C.Counter()
        for x in rows(outer/'audit/intents.csv'):
            if int(x['actor_id']) in persons:
                k=int(x['day']),int(x['actor_id']); intents[k]+=int(x['spent']); counts[k]+=1
        assert len(actor)==len(counts)==36500 and actor.keys()==counts.keys() and set(counts.values())=={1}
        daily={int(x['day']):int(x['government_spending']) for x in rows(outer/'audit/daily.csv')}; dsum=C.Counter(); reasons={}; price={}
        for day in range(1,366):
            j=load(run/f'day-{day}/day.json')
            for x in j['economy']['shortfalls']:
                assert x['food']=='2'; reasons[day,int(x['actor_id'])]=x['reason']
            pp={int(x['price']) for x in j['next_day']['prices'] if x['seller'] in ('109','110') and x['product_id']=='1'}
            assert pp=={11}; price[day+1]=11
        groups=C.defaultdict(C.Counter); individual=[]
        for i,opening in persons.items():
            cash=opening; taxcum=grosscum=extra=0; out=C.Counter(); tier=f"{'owner' if i in owners else 'nonowner'}_{7+(i>32)}"; first=None; first_shadow=None
            for day in range(1,366):
                x=actor[day,i]; closing=int(x['cash']); w,d,t=(int(x[k]) for k in ('gross_wages','gross_distributions','income_tax')); food=intents[day,i]
                r=closing-cash-w-d+t+food; assert r==7+(i>32), (seed,day,i,r)
                dsum[day]+=r; grosscum+=w+d; taxcum+=t; assert taxcum==grosscum*7000//10000
                reason=reasons.get((day,i)); assert int(x['food_need'])-int(x['food_fulfilled'])==(2 if reason else 0)
                if reason:
                    assert day>1 and food==0; extra+=price[day]
                shadow=closing-extra
                if first_shadow is None and shadow<0: first_shadow=day
                if reason=='CASH_SHORTAGE' and first is None: first=day
                for window in (['all']+(['last90'] if day>=276 else [])):
                    g=groups[tier,window]; g.update(person_days=1,wages=w,distributions=d,tax=t,support=r,spend=food,delta=closing-cash,cash_short=int(reason=='CASH_SHORTAGE'),stock_short=int(reason=='STOCK_SHORTAGE'),missing=int(reason is not None),extra=price[day] if reason else 0)
                cash=closing
            groups[tier,'all'].update(persons=1,closing=cash,shadow_negative=int(cash-extra<0),actual_negative=int(cash<0),ever_shadow_negative=int(first_shadow is not None),ever_cash_short=int(first is not None))
            individual.append(dict(actor=i,tier=tier,actual=cash,shadow=cash-extra,first_cash_short=first,first_shadow_negative=first_shadow))
        assert daily==dict(dsum)
        for g in groups.values(): assert g['delta']==g['wages']+g['distributions']-g['tax']+g['support']-g['spend']
        return dict(seed=seed,groups={f'{tier}/{win}':dict(g) for (tier,win),g in groups.items()},individual=individual,reasons=dict(C.Counter(reasons.values())))
if __name__=='__main__':
    root=pathlib.Path(sys.argv[1]); records=load(root/'originals-verified.json')['seeds']; assert len(records)==10
    for record in records: print(json.dumps(analyze(root,record),separators=(',',':')),flush=True)
