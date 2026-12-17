// Research-only synthetic oracle; not the C++ model or its test suite.
function runFixtures(){
 const assert=(x,m)=>{if(!x)throw Error(m)};
 const eq=(a,b,m)=>assert(JSON.stringify(a)===JSON.stringify(b),m+": "+JSON.stringify(a));
 function replay(f){
  let cash=f.cash, remaining=f.need, sold=0, spent=0, holds={}, shops=JSON.parse(JSON.stringify(f.shops)), queries=[], accepted=new Map(), sellerSales={};
  const stock=()=>Object.values(shops).reduce((a,s)=>a+s.stock,0), opening=stock();
  const reservedCash=()=>Object.values(holds).reduce((a,h)=>a+h.qty*h.price,0);
  for(const e of f.events){
   const [id,op,seller,qty,key]=e;
   if(accepted.has(id)){eq(accepted.get(id),e,"conflicting event");continue}
   const s=shops[seller];assert(s&&qty>0&&Number.isInteger(qty),"invalid event");
   const units=s.product==="bread"?2:1, price=s.price;
   const own=Object.values(holds).filter(h=>h.seller===seller).reduce((a,h)=>a+h.qty,0);
   const available=Math.max(0,Math.min(s.stock-(s.external||0)-own,s.handling-own));
   const affordable=Math.min(Math.floor((cash-reservedCash())/price),Math.ceil(remaining/units));
   if(op==="ask"){
     queries.push({seller,product:s.product,qty:Math.min(qty,affordable),available,reason:affordable===0?"cash":available===0?(s.stock===0?"stock":"availability"):"available"});
   }else if(op==="reserve"){
     assert(!holds[key]&&qty<=available&&qty<=affordable,"invalid reservation");
     holds[key]={seller,qty,price};
   }else if(op==="cancel"){
     assert(holds[key]&&holds[key].seller===seller&&holds[key].qty===qty,"invalid cancel");delete holds[key];
   }else if(op==="buy"){
     assert(qty<=available&&qty<=affordable,"invalid settlement");
     s.stock-=qty;s.handling-=qty;cash-=qty*price;spent+=qty*price;sold+=qty;
     remaining=Math.max(0,remaining-qty*units);sellerSales[seller]=(sellerSales[seller]||0)+qty;
   }else throw Error("unknown op");
   accepted.set(id,e);assert(cash>=reservedCash()&&remaining>=0,"state bounds");
   eq(cash+spent,f.cash,"cash conservation");eq(stock()+sold,opening,"stock conservation");
  }
  return {fulfilled:f.need-remaining,remaining,spent,sold,held:reservedCash(),queryQty:queries.reduce((a,q)=>a+q.qty,0),reasons:queries.map(q=>q.reason),sellerSales};
 }
 const b=(stock,handling=10,external=0)=>({product:"bread",stock,price:11,handling,external});
 const w=(stock)=>({product:"wheat",stock,price:4,handling:10,external:0});
 const fixtures=[
  {id:"F1",need:2,cash:10,shops:{A:b(1)},events:[["1","ask","A",1]],expected:[0,2,0,0,0,0,["cash"]]},
  {id:"F2",need:2,cash:100,shops:{A:b(0)},events:[["1","ask","A",1]],expected:[0,2,0,0,0,1,["stock"]]},
  {id:"F3",need:2,cash:100,shops:{A:b(0),B:b(1)},events:[["1","ask","A",1],["2","buy","B",1]],expected:[2,0,11,1,0,1,["stock"]]},
  {id:"F4",need:4,cash:100,shops:{A:b(1),B:b(1)},events:[["1","ask","A",2],["2","buy","A",1],["3","buy","B",1]],expected:[4,0,22,2,0,2,["available"]]},
  {id:"F5",need:2,cash:100,shops:{A:b(0),B:w(2)},events:[["1","ask","A",1],["2","buy","B",2]],expected:[2,0,8,2,0,1,["stock"]]},
  {id:"F6",need:2,cash:100,shops:{A:b(1)},events:[["1","reserve","A",1,"r"],["2","cancel","A",1,"r"]],expected:[0,2,0,0,0,0,[]]},
  {id:"F7",need:2,cash:100,shops:{A:b(1,10,1)},events:[["1","ask","A",1]],expected:[0,2,0,0,0,1,["availability"]]}
 ];
 let results=[];
 for(const f of fixtures){const r=replay(f);eq([r.fulfilled,r.remaining,r.spent,r.sold,r.held,r.queryQty,r.reasons],f.expected,f.id);results.push({id:f.id,...r})}
 const base=fixtures[2];eq(replay({...base,events:[...base.events,base.events[1]]}),replay(base),"idempotence");
 for(const [name,f] of [["conflicting_id",{...base,events:[...base.events,["2","buy","A",1]]}],["unaffordable",{...fixtures[0],events:[["1","buy","A",1]]}],["unavailable",{...fixtures[6],events:[["1","buy","A",1]]}],["double_hold",{...fixtures[5],events:[["1","reserve","A",1,"r"],["2","reserve","A",1,"s"]]}]]){
  let rejected=false;try{replay(f)}catch{rejected=true}assert(rejected,name);results.push({id:name,rejected:true});
 }
 results.push({id:"duplicate_event",unchanged:true});
 return results;
}
console.log(JSON.stringify(runFixtures(), null, 2));
