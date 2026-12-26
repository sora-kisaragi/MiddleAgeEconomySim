import csv, hashlib, io, json, pathlib, re, subprocess, sys, tarfile, zipfile
from collections import Counter, defaultdict


def sha(b):
    return hashlib.sha256(b).hexdigest()


def analyze(path, record):
    seed = record['seed']
    assert sha(path.read_bytes()) == record['outer_zip_sha256']
    root = f'issue-78/baseline/B0-{seed}-365/'
    run = root + f'B0-{seed}-365/'
    data, hashes = {}, {}
    with zipfile.ZipFile(path) as z:
        bundle = z.read(f'B0-{seed}.tar.zst')
        assert sha(bundle) == record['raw_bundle_sha256']
    # Temporary tar stream; avoid retaining journals or unrelated daily payloads.
    with subprocess.Popen(['zstd', '-dc'], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        import threading
        def feed():
            with proc.stdin as stream:
                stream.write(bundle)
        writer = threading.Thread(target=feed)
        writer.start()
        with tarfile.open(fileobj=proc.stdout, mode='r|') as tar:
            for member in tar:
                if not member.isfile():
                    continue
                if member.name.startswith(run):
                    rel = member.name[len(run):]
                    payload = tar.extractfile(member).read()
                    hashes[rel] = sha(payload)
                    if rel in ('config.json', 'manifest.json') or re.fullmatch(r'day-\d+/(day.json|actors.csv)', rel):
                        data[rel] = payload
                elif member.name == root+'economy.json':
                    assert sha(tar.extractfile(member).read()) == record['stored_economy_sha256']
        writer.join()
        assert proc.wait() == 0
    assert hashes['manifest.json'] == record['manifest_sha256']
    manifest = json.loads(data['manifest.json'])
    assert manifest['last_committed_day'] == '365'
    assert len(manifest['files']) == record['archived_members_with_verified_manifest']
    for item in manifest['files']:
        assert hashes[item['path']] == item['sha256'], item['path']
    config = json.loads(data['config.json'])
    assert config['seed'] == seed and config['rng_version'] == 'personality-sha256-v1'
    assert config['source_config_sha256'] == 'bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237'
    people = sorted(int(x['actor_id']) for x in config['actors'] if x['kind']=='person')
    owners = {int(x['owner']) for x in config['actors'] if x['kind']=='business'}
    assert len(people)==100 and len(owners)==12
    rank_bins = defaultdict(Counter)
    groups = defaultdict(Counter)
    shortfall = defaultdict(Counter)
    applications = Counter()
    for d in range(1,366):
        rot = (d-1)%len(people)
        order = people[rot:]+people[:rot]
        rank = {p:i+1 for i,p in enumerate(order)}
        day = json.loads(data[f'day-{d}/day.json'])
        assert int(day['day'])==d
        seen = list(dict.fromkeys(int(x['actor_id']) for x in day['decisions'] if x['phase']=='3' and '.job-application.' in x['decision_id']))
        applications['days'] += 1
        applications['subsequence'] += seen == sorted(seen,key=rank.get)
        applications['unique_person_days'] += len(seen)
        buy = list(dict.fromkeys(int(x['actor_id']) for x in day['decisions'] if x['phase']=='8'))
        applications['purchase_order_matches'] += buy == order
        rows = {int(x['actor_id']):x for x in csv.DictReader(io.StringIO(data[f'day-{d}/actors.csv'].decode())) if x['kind']=='person'}
        assert set(rows)==set(people)
        reasons = {int(x['actor_id']):x['reason'] for x in day['economy']['shortfalls']}
        for p in people:
            a=rows[p]; wage=int(a['wage_gross']); div=int(a['distribution_gross']); tax=int(a['income_tax'])
            cohort='owner' if p in owners else 'nonowner'
            bucket=str((rank[p]-1)//10+1)
            for c in (rank_bins[bucket],groups[cohort]):
                c['person_days']+=1; c['wage']+=wage; c['dividend']+=div; c['tax']+=tax
                c['positive_wage']+=wage>0; c['applications']+=p in seen
                c['cash_shortage']+=reasons.get(p)=='CASH_SHORTAGE'; c['stock_shortage']+=reasons.get(p)=='STOCK_SHORTAGE'
            if d>=276:
                c=groups[cohort+'_last90']; c['person_days']+=1; c['wage']+=wage; c['dividend']+=div; c['tax']+=tax; c['positive_wage']+=wage>0
                if d==365: c['end_cash']+=int(a['cash'])
            if d==275: groups[cohort+'_last90']['start_cash']+=int(a['cash'])
            if p in reasons:
                c=shortfall[reasons[p]]; c['person_days']+=1; c['zero_wage']+=wage==0; c['wage']+=wage; c['owner']+=p in owners; c['application']+=p in seen
                c['rank_min']=min(c.get('rank_min',101),rank[p]); c['rank_max']=max(c.get('rank_max',0),rank[p])
    return dict(seed=seed,manifest_files=len(manifest['files']),applications=applications,rank_bins=rank_bins,groups=groups,shortfall=shortfall)


if __name__=='__main__':
    folder=pathlib.Path(sys.argv[1]); ledger=json.loads((folder/'originals-verified.json').read_text())
    for record in ledger['seeds']:
        result=analyze(folder/f"issue-78-B0-{record['seed']}.zip",record)
        print(json.dumps(result,sort_keys=True),flush=True)
