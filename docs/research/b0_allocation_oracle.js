// Research-only arithmetic oracle. No C++ simulation, no policy change.
function analyze(csv){
  const [h,...ls]=csv.trim().split(/\r?\n/), keys=h.split(",");
  const out={rows:0,plannedBatches:0,observedBatches:0,sequentialBatches:0,reverseBatches:0,unitProportionalBatches:0,batchProportionalBatches:0,unitWorseDays:0,unitTieDays:0,batchTieDays:0};
  const detail=[];
  function check(ok,msg){if(!ok)throw Error(msg)}
  function allocate(total,a,b){
    const d=a+b;check(total>=0&&total<=d,"allocation bounds");
    let x=Math.floor(total*a/d),y=Math.floor(total*b/d);
    const ra=total*a%d,rb=total*b%d;
    const tie=x+y<total&&ra===rb;
    if(x+y<total){if(ra>=rb)x++;else y++;}
    check(x+y===total&&x<=a&&y<=b,"allocation conservation");
    return {x,y,tie};
  }
  for(const l of ls){
    const v=l.split(",");check(v.length===keys.length,"column count");
    const r=Object.fromEntries(keys.map((k,i)=>[k,Number(v[i])]));
    check(Object.values(r).every(Number.isSafeInteger),"noninteger");
    const b=r.planned_batches,a=r.wheat_required/2-b,s=r.wheat_chain_plan+r.wheat_chain_open;
    check(Number.isInteger(a)&&a>0&&b>0&&s===2*(a+b)-2&&r.actual_batches===b-1&&r.wheat_chain_actual===r.wheat_chain_plan&&r.first_bakery!==r.bakery,"unexpected input");
    const unit=allocate(s,2*a,2*b),batch=allocate(s/2,a,b);
    const u=Math.floor(unit.x/2)+Math.floor(unit.y/2),z=batch.x+batch.y;
    check(z===a+b-1,"batch allocation");
    out.rows++;out.plannedBatches+=a+b;out.observedBatches+=a+r.actual_batches;out.sequentialBatches+=a+b-1;out.reverseBatches+=a+b-1;out.unitProportionalBatches+=u;out.batchProportionalBatches+=z;
    if(u<z)out.unitWorseDays++;if(unit.tie)out.unitTieDays++;if(batch.tie)out.batchTieDays++;
    detail.push({seed:r.seed,day:r.day,firstPlan:a,secondPlan:b,wheat:s,unitFirst:unit.x,unitSecond:unit.y,unitBatches:u,batchFirst:batch.x,batchSecond:batch.y,batchBatches:z});
  }
  check(out.rows===45,"expected 45 gap rows");
  return {summary:out,detail};
}
if (require.main === module) { const fs=require('node:fs'); console.log(JSON.stringify(analyze(fs.readFileSync(process.argv[2], 'utf8')), null, 2)); }
module.exports={analyze};
