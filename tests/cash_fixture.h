#pragma once
#include "system/simulation.h"

// Construct one fixed initial allocation. Never infer funding during execution.
inline std::shared_ptr<RuntimeGoods> bindCash(std::initializer_list<Agent*> agents) {
    using namespace economy;
    std::vector<ActorSpec> specs{{"owner", "owner", ActorKind::Person}};
    std::vector<std::pair<Agent*,std::string>> keys;
    bool hasGovernment=false, hasLender=false;
    FiscalSetup fiscal;
    std::string owner_key="owner";
    int index=0;
    for(auto* agent:agents) {
        if(!dynamic_cast<Government*>(agent) && !dynamic_cast<LoanProvider*>(agent) && !dynamic_cast<Business*>(agent)) {
            owner_key="a"+std::to_string(index);break;
        }
        ++index;
    }
    int next=0;
    for(auto* agent:agents) {
        const auto key="a"+std::to_string(next++);
        ActorKind kind=ActorKind::Person;
        if(auto* government=dynamic_cast<Government*>(agent)) {kind=ActorKind::Government;hasGovernment=true;fiscal.tax_basis_points=static_cast<std::int64_t>(government->tax_rate)*100;}
        else if(dynamic_cast<LoanProvider*>(agent)) {kind=ActorKind::Lender;hasLender=true;}
        else if(dynamic_cast<Business*>(agent)) kind=ActorKind::Business;
        specs.emplace_back(key,key,kind,kind==ActorKind::Business?owner_key:"");
        keys.emplace_back(agent,key);
    }
    if(!hasGovernment) specs.emplace_back("government","government",ActorKind::Government);
    if(!hasLender) specs.emplace_back("lender","lender",ActorKind::Lender);
    auto registry=std::make_shared<ActorRegistry>(ActorRegistry::fromSpecs(specs));
    std::map<AccountId,Money> cash;
    for(const auto& row:keys) cash.emplace(registry->accountFor(registry->actorByKey(row.second).id).id,Money(row.first->money));
    auto runtime=std::make_shared<RuntimeGoods>(registry,GoodsSetup{},std::map<std::string,ProductId>{},cash,fiscal);
    runtime->beginDay();
    std::map<ActorId,Quantity> capacities;
    for(const auto& spec:specs)if(spec.kind==ActorKind::Person)capacities.emplace(registry->actorByKey(spec.key).id,Quantity(1));
    if(!runtime->startLaborDay(capacities))throw std::runtime_error("cash fixture capacity rejected");
    for(const auto& row:keys) {row.first->id=registry->actorByKey(row.second).id;row.first->runtime_goods=runtime;}
    return runtime;
}
