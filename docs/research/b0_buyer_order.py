"""Read-only B0 household rank/shortfall analysis and fixed-marginal allocation oracle.
python b0_buyer_order.py originals-verified.json issue-78-B0-*.zip
No simulation rerun. Counterfactuals hold each day's cash-shortage identities and stock-shortage count fixed.
"""
import collections as C, csv, hashlib, json, pathlib as P, random, statistics as S, subprocess, sys, tarfile, tempfile, zipfile
BUILD='642179102440cce7bc92cc82355875de763ecefd'
CFG='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
PEOPLE=list(range(1,101))
def sha(p):
    with p.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
def load(p): return json.loads(p.read_text())
def rotate(day,stride):
    k=((day-1)*stride)%100
    return PEOPLE[k:]+PEOPLE[:k]
def summarize(days,method,seed,rep=0):
    counts=C.Counter(); last=C.Counter(); stock_streak=C.Counter(); all_streak=C.Counter(); max_stock=0; max_all=0; observed_match=0
    for day,cash,stock,order in days:
        if method=='actual': missed=stock
        elif method=='random':
            eligible=[x for x in PEOPLE if x not in cash]
            key=f'B0-rank-oracle-v1:{seed}:{rep}:{day}'.encode()
            rng=random.Random(int.from_bytes(hashlib.sha256(key).digest(),'big'))
            missed=set(rng.sample(eligible,len(stock)))
        else:
            stride={'rotate1':1,'rotate37':37,'fixed':0}[method]
            eligible=[x for x in rotate(day,stride) if x not in cash]
            missed=set(eligible[len(eligible)-len(stock):])
        assert len(missed)==len(stock) and not missed&cash
        observed_match+=missed==stock
        for a in PEOPLE:
            stock_streak[a]=stock_streak[a]+1 if a in missed else 0
            all_streak[a]=all_streak[a]+1 if a in missed or a in cash else 0
            max_stock=max(max_stock,stock_streak[a]);max_all=max(max_all,all_streak[a])
            if a in missed:counts[a]+=1
            if day>=336 and (a in missed or a in cash):last[a]+=1
    return dict(max_stock_streak=max_stock,max_all_streak=max_all,stock_person_days=sum(counts.values()),stock_affected=len(counts),max_person_stock_days=max(counts.values(),default=0),sd_person_stock_days=round(S.pstdev([counts[a] for a in PEOPLE]),6),last30_min_fulfillment_days=30-max(last.values(),default=0),last30_people_below90=sum(last[a]>3 for a in PEOPLE),observed_match_days=observed_match)
def analyze(z,meta):
    assert sha(z)==meta['outer_zip_sha256']
    with tempfile.TemporaryDirectory() as tmp:
        t=P.Path(tmp)
        with zipfile.ZipFile(z) as f:
            names=f.namelist();assert len(names)==2 and all(P.Path(n).name==n for n in names)
            arc=next(n for n in names if n.endswith('.tar.zst'));chk=next(n for n in names if n.endswith('.sha256'));f.extractall(t)
        assert sha(t/arc)==meta['raw_bundle_sha256']==(t/chk).read_text().split()[0]
        with (t/'a.tar').open('wb') as out:subprocess.run(['zstd','-dc',str(t/arc)],stdout=out,check=True)
        with tarfile.open(t/'a.tar') as tf:tf.extractall(t,filter='data')
        p,=t.rglob('manifest.json');p=p.parent;m=load(p/'manifest.json');cfg=load(p/'config.json');seed=int(cfg['seed'])
        assert cfg['code_revision']==BUILD and cfg['source_config_sha256']==CFG and seed==int(meta['seed'])
        assert sha(p/'manifest.json')==meta['manifest_sha256'] and sha(p/'journal.bin')==meta['journal_sha256']
        assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
        for x in m['files']: assert sha(p/x['path'])==x['sha256']
        owners={int(a['owner']) for a in cfg['actors'] if a['kind']=='business' and a['owner'] is not None}
        rank=C.defaultdict(C.Counter); days=[]; first=C.Counter(); cash_actor=C.Counter(); stock_actor=C.Counter(); cstats={}; rank_match=0; cashs={}; price=C.Counter(); bakery_order=C.Counter()
        for day in range(1,366):
            q=p/f'day-{day}';d=load(q/'day.json');a={int(x['actor_id']):x for x in csv.DictReader((q/'actors.csv').open()) if x['kind']=='person'};assert set(a)==set(PEOPLE)
            order=list(dict.fromkeys(int(x['actor_id']) for x in d['decisions'] if x['phase']=='8' and int(x['actor_id']) in a));assert sorted(order)==PEOPLE
            rank_match+=order==rotate(day,1); first[order[0]]+=1; ranks={x:i+1 for i,x in enumerate(order)}
            by={k:set() for k in ('CASH_SHORTAGE','STOCK_SHORTAGE')};short={}
            for s in d['economy']['shortfalls']:
                i=int(s['actor_id']);assert int(s['food'])==2 and i not in short and s['reason'] in by
                short[i]=2;by[s['reason']].add(i);rank[s['reason']][ranks[i]]+=1
            assert all(short.get(i,0)==int(x['food_shortage'])==int(x['food_need'])-int(x['food_fulfilled']) for i,x in a.items())
            cash,stock=by['CASH_SHORTAGE'],by['STOCK_SHORTAGE'];cash_actor.update(cash);stock_actor.update(stock);days.append((day,cash,stock,order))
            bakery=[x for x in dict.fromkeys(int(x['actor_id']) for x in d['decisions'] if x['phase']=='5') if x in (101,102)]
            bakery_order[','.join(map(str,bakery))]+=1
            if day in (1,240,275,365):cashs[day]={i:int(x['cash']) for i,x in a.items()}
            for v in d['next_day']['prices']:
                if v['product_id']=='1':price[str(v['price'])]+=1
        actual=summarize(days,'actual',seed)
        eco=load(p.parent/'economy.json') if (p.parent/'economy.json').exists() else load(next(t.rglob('economy.json')))
        assert eco['economic_status']=='failed' and sha(next(t.rglob('economy.json')))==meta['stored_economy_sha256']
        assert actual['max_all_streak']==max(int(x['longest_fasting']) for x in eco['life']['households'].values())
        assert sum(stock_actor.values())==actual['stock_person_days']
        for day,bal in cashs.items():
            xs=sorted(bal.values());n=len(xs);total=sum(xs);gini=sum((2*i-n-1)*v for i,v in enumerate(xs,1))/(n*total) if total else None
            cstats[day]=dict(total=total,gini=gini,bottom50_share=sum(xs[:50])/total,top10_share=sum(xs[-10:])/total,owner_share=sum(bal[i] for i in owners)/total,min_cash=xs[0],median_cash=S.median(xs))
        return dict(seed=seed,rng_version=cfg['rng_version'],manifest_files=len(m['files']),rank_match=rank_match,rank_decile={k:{str(j):sum(v for i,v in h.items() if (i-1)//10+1==j) for j in range(1,11)} for k,h in rank.items()},stock_rank_min=min(rank['STOCK_SHORTAGE'],default=None),cash_rank_min=min(rank['CASH_SHORTAGE'],default=None),cash_rank_max=max(rank['CASH_SHORTAGE'],default=None),first_min=min(first.values()),first_max=max(first.values()),cash_person_days=sum(cash_actor.values()),cash_affected=len(cash_actor),bakery_order=dict(bakery_order),price=dict(price),cash_distribution=cstats,actual=actual,rotate1=summarize(days,'rotate1',seed),rotate37=summarize(days,'rotate37',seed),fixed=summarize(days,'fixed',seed),random=[summarize(days,'random',seed,r) for r in range(20)])
if __name__=='__main__':
    meta={int(x['seed']):x for x in load(P.Path(sys.argv[1]))['seeds']}
    for name in sys.argv[2:]:
        z=P.Path(name);seed=int(z.stem.split('-')[-1]);print(json.dumps(analyze(z,meta[seed]),sort_keys=True),flush=True)
