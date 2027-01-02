import csv,hashlib,io,json,sys,tarfile,zipfile,subprocess,collections
from pathlib import Path
root=Path(sys.argv[1]); sha=lambda b:hashlib.sha256(b).hexdigest()
index=json.loads((root/'originals-verified.json').read_text()); total=collections.defaultdict(lambda:[0,0,0,0]); per=[]
for s in index['seeds']:
 seed=s['seed']; path=root/f'issue-78-B0-{seed}.zip'; assert sha(path.read_bytes())==s['outer_zip_sha256']; cash={}; first={}; prices={}; digests={}; manifest=None; config=None; econ=None; n=0
 with zipfile.ZipFile(path) as z:
  bundle=z.read(f'B0-{seed}.tar.zst'); assert sha(bundle)==s['raw_bundle_sha256']; p=subprocess.Popen(['zstd','-dc'],stdin=subprocess.PIPE,stdout=subprocess.PIPE); import threading
  t=threading.Thread(target=lambda:(p.stdin.write(bundle),p.stdin.close()));t.start()
  with tarfile.open(fileobj=p.stdout,mode='r|') as tar:
   for m in tar:
    if not m.isfile():continue
    b=tar.extractfile(m).read(); name=m.name; prefix=f'issue-78/baseline/B0-{seed}-365/B0-{seed}-365/'
    if name.endswith('/economy.json'):econ=sha(b)
    if not name.startswith(prefix):continue
    rel=name[len(prefix):]; digests[rel]=sha(b)
    if rel=='manifest.json':manifest=json.loads(b)
    elif rel=='config.json':config=json.loads(b)
    elif rel.endswith('/actors.csv'):
     d=int(rel.split('/')[0].split('-')[1]);cash[d]={int(r['actor_id']):int(r['cash']) for r in csv.DictReader(io.StringIO(b.decode())) if r['kind']=='person'}
    elif rel.endswith('/day.json'):
     d=int(rel.split('/')[0].split('-')[1]);j=json.loads(b);prices[d]=int(next(x['next_reference_price'] for x in j['products'] if x['product_id']=='1'))
     for x in j['economy']['shortfalls']:
      if x['reason']=='CASH_SHORTAGE': a=int(x['actor_id']);first[a]=min(first.get(a,366),d)
  t.join();assert p.wait()==0
 assert manifest['last_committed_day']=='365' and len(manifest['files'])==1462
 assert all(digests[x['path']]==x['sha256'] for x in manifest['files']); assert digests['manifest.json']==s['manifest_sha256']; assert econ==s['stored_economy_sha256']; assert config['code_revision']=='642179102440cce7bc92cc82355875de763ecefd' and config['source_config_sha256']=='bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'; assert len(cash)==365 and all(len(x)==100 for x in cash.values()); assert all(x==11 for d,x in prices.items() if d in (180,240,300))
 row={'seed':seed,'first_cash_shortage':len(first),'metrics':{}}
 for d,h in [(180,30),(180,90),(180,185),(240,30),(240,90),(300,30),(300,65)]:
  for rule in ['reserve14','trend30']:
   k=f'{d}/{h}/{rule}'; counts=[0,0,0,0]
   for a,c in cash[d].items():
    if first.get(a,366)<=d:continue
    actual=first.get(a,366)<=d+h
    # 30-day observed cash change (not recurring income); rational integer projection; price held fixed.
    pred=c<14*prices[d] if rule=='reserve14' else 30*c+h*min(0,c-cash[d-30][a])<30*prices[d]
    i=0 if pred and actual else 1 if pred else 3 if actual else 2;counts[i]+=1;total[k][i]+=1
   row['metrics'][k]=counts
 per.append(row);print(seed,'verified',flush=True)
print(json.dumps({'totals':dict(total),'per_seed':per},indent=2))
