// Synthetic single-day projection comparison, not actual C++ or an independent implementation.
// Expected values are handwritten; exact replay is represented by no new event.
function runF8(){
  const eligible=e=>e.reason==="InsufficientGoods"||(e.reason==="None"&&e.state==="PartiallyFilled");
  const states=new Set(["Filled","PartiallyFilled","Rejected"]);
  const historical=(fixture,seller)=>{
    const seen=new Set();let residual=0;
    for(const e of [...fixture.events].reverse()){
      if(!states.has(e.state)||seen.has(e.intent)) continue;
      seen.add(e.intent);
      const o=fixture.orders[e.order];
      if(eligible(e)&&o.seller===seller) residual+=o.planned;
    }
    return (fixture.sold[seller]??0)+residual;
  };
  const active=(fixture,seller)=>{
    const o=fixture.orders[fixture.current];
    return (fixture.sold[seller]??0)+(o&&o.seller===seller&&eligible(o)?o.planned:0);
  };
  const ev=(order,reason="InsufficientGoods",state="Rejected",revision=2)=>({intent:1,order,reason,state,revision});
  const ord=(seller,planned,reason="InsufficientGoods",state="Rejected")=>({seller,planned,reason,state});
  const base={events:[ev(1)],orders:{1:ord("A",1)},current:1,sold:{}};
  const stale={...base,events:[...base.events,ev(2,"StaleIntent")],orders:{...base.orders,2:ord("A",0,"StaleIntent")}};
  const fixtures=[
    ["control",base,"A",1,1],
    ["stale-same-seller",stale,"A",0,1],
    ["stale-other-seller",{...stale,orders:{...stale.orders,2:ord("B",0,"StaleIntent")}},"A",0,1],
    ["stale-after-partial",{...stale,events:[ev(1,"None","PartiallyFilled"),ev(2,"StaleIntent")],orders:{1:ord("A",1,"None","PartiallyFilled"),2:ord("A",0,"StaleIntent")},sold:{A:1}},"A",1,2],
    ["cancel",{...base,events:[ev(1),ev(1,"None","Cancelled",3)],orders:{1:ord("A",0)},current:null},"A",0,0],
    ["replace-A",{...base,events:[ev(1),ev(1,"None","Replaced"),ev(2,"InsufficientGoods","Rejected",3)],orders:{1:ord("A",0),2:ord("B",1)},current:2},"A",0,0],
    ["replace-B",{...base,events:[ev(1),ev(1,"None","Replaced"),ev(2,"InsufficientGoods","Rejected",3)],orders:{1:ord("A",0),2:ord("B",1)},current:2},"B",1,1],
    ["exact-replay-no-event",base,"A",1,1],
    ["funds-policy",{...base,events:[ev(1,"InsufficientFunds")],orders:{1:ord("A",1,"InsufficientFunds")}},"A",0,0],
    ["invalid-rejection",{...stale,events:[ev(1),ev(2,"InvalidRequest")],orders:{...base.orders,2:ord("A",0,"InvalidRequest")}},"A",0,1]
  ];
  return fixtures.map(([name,f,seller,wantH,wantA])=>{
    const h=historical(f,seller),a=active(f,seller);
    if(h!==wantH||a!==wantA)throw Error(name+" "+h+" "+a);
    return {name,historical:h,eligibleActive:a,difference:a-h};
  });
}
if (typeof require !== 'undefined' && require.main === module) console.log(JSON.stringify(runF8(),null,2));
if (typeof module !== 'undefined') module.exports = {runF8};
