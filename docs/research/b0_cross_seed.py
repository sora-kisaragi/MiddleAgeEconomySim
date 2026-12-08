"""Read-only analysis of trusted 365-day artifacts; Python 3.12+, zstd. Usage: python b0_cross_seed.py ZIP ..."""
import collections as C,csv,hashlib,json,pathlib,subprocess,sys,tarfile,tempfile,zipfile
P=pathlib.Path
BUILD='642179102440cce7bc92cc82355875de763ecefd'; CFG='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'; PLAN='96f1b5bfbfeaf6bf92eed81ec53cdc223c4653a30880b3ed3a10b467deedabc4'
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def load(p):return json.loads(p.read_text())
def analyze(path):
    with tempfile.TemporaryDirectory() as tmp:
        t=P(tmp)
        with zipfile.ZipFile(path) as z:
            names=z.namelist();assert len(names)==2 and all(P(n).name==n for n in names)
            arc,=[n for n in names if n.endswith('.tar.zst')];chk,=[n for n in names if n.endswith('.sha256')];z.extractall(t)
        assert (t/chk).read_text().split()[0]==sha(t/arc)
        with (t/'a.tar').open('wb') as f:subprocess.run(['zstd','-dc',str(t/arc)],stdout=f,check=True)
        with tarfile.open(t/'a.tar') as tf:tf.extractall(t,filter='data')
        p,=t.rglob('manifest.json');p=p.parent;m=load(p/'manifest.json');cfg=load(p/'config.json')
        assert m['last_committed_day']==m['last_exported_day']=='365' and m['exit_reason']=='finished'
        for f in m['files']:assert sha(p/f['path'])==f['sha256'],f['path']
        seed=int(cfg['seed']);old=path.name.startswith('issue-78-B0-'); ep=list(t.rglob('economy.json'));ap=list(t.rglob('audit.json'));eco=load(ep[0]) if len(ep)==1 else None
        if old:assert cfg['code_revision']==BUILD and cfg['source_config_sha256']==CFG and path.name==f'issue-78-B0-{seed}.zip' and eco['plan_sha256']==PLAN and eco['journal_sha256']==sha(p/'journal.bin') and load(ap[0])['evidence_status']=='complete' and eco['economic_status']=='failed'
        owners={int(a['owner']) for a in cfg['actors'] if a['kind']=='business' and a['owner'] is not None}
        total=C.Counter();last=C.Counter();first={};ranks=C.defaultdict(C.Counter);price=C.Counter();cash={};days=[];streak=C.Counter();longest=C.Counter();perlast=C.Counter();needlast=C.Counter()
        for day in range(1,366):
            q=p/f'day-{day}';d=load(q/'day.json')
            with (q/'actors.csv').open() as f:people={int(a['actor_id']):a for a in csv.DictReader(f) if a['kind']=='person'}
            assert len(people)==100
            seq=list(dict.fromkeys(int(x['actor_id']) for x in d['decisions'] if x['phase']=='8' and int(x['actor_id']) in people));rank={x:i+1 for i,x in enumerate(seq)}
            by=C.Counter();today=C.Counter()
            for s in d['economy']['shortfalls']:
                a,n,k=int(s['actor_id']),int(s['food']),s['reason'];by[a]+=n;today[k]+=n;total[k]+=n;first.setdefault(k,day);ranks[k][(rank[a]-1)//10+1 if a in rank else 'missing']+=n
                if day>=336:last[k]+=n
            for a,x in people.items():
                n,f=int(x['food_need']),int(x['food_fulfilled']);assert by[a]==int(x['food_shortage'])==n-f
                streak[a]=streak[a]+1 if f==0 and n>0 else 0;longest[a]=max(longest[a],streak[a])
                if day>=336:perlast[a]+=f;needlast[a]+=n
            if day in (275,365):cash[day]={a:int(x['cash']) for a,x in people.items()}
            for v in d['next_day']['prices']:
                if v['product_id']=='1':price[f"{v['seller']}:{v['price']}"]+=1
            targets=sum(int(x['target_stock']) for x in d['next_day']['shops'] if x['product_id']=='1');prod=sum(int(x['activity']) for x in d['economy']['operations'] if x['actor_id'] in ('101','102'))
            days.append({'day':day,'shortfall':dict(today),'shop_target':targets,'bread_activity':prod})
        groups={name:{'count':len(ids),'cash275':sum(cash[275][i] for i in ids),'cash365':sum(cash[365][i] for i in ids),'lost_cash':sum(cash[365][i]<cash[275][i] for i in ids)} for name,ids in [('owners',owners),('nonowners',set(cash[365])-owners)]}
        if eco:
            assert int(eco['life']['population_fulfilled'])==sum(perlast.values()) and int(eco['life']['population_need'])==sum(needlast.values())
            for a,x in eco['life']['households'].items():assert int(x['fulfilled'])==perlast[int(a)] and int(x['longest_fasting'])==longest[int(a)]
        return dict(seed=seed,old=old,zip_sha256=sha(path),archive_sha256=sha(t/arc),manifest_sha256=sha(p/'manifest.json'),manifest_files=len(m['files']),build=cfg['code_revision'],config=cfg['source_config_sha256'],total=total,last30=last,first_day=first,rank_decile_units=ranks,bread_quotes=price,groups=groups,food_last30=sum(perlast.values()),min_food_last30=min(perlast.values()),max_fasting=max(longest.values()),first_target_below100=next((x['day'] for x in days if x['shop_target']<100),None),last_target=days[-1]['shop_target'],last_activity=days[-1]['bread_activity'],economic_status=eco['economic_status'] if eco else None,days=days)
if __name__=='__main__':
    for arg in sys.argv[1:]:print(json.dumps(analyze(P(arg)),separators=(',',':')),flush=True)
