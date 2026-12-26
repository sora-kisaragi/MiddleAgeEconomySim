#pragma once
#include "core/settlement_service.h"

namespace economy {
class DecisionDriver;
class DecisionRequest;
class IDecisionPolicy;
struct DecisionExecution;
struct DecisionResponse;
}

namespace economy::circulation {
struct EmploymentPlan;
struct OpenJobs;
struct EmploymentDay;
struct BusinessPlan;
struct ProcurementCycle;
struct ProcurementPlan;
struct ProcurementResult;
struct MerchantRestockCycle;
struct MerchantRestockResult;
struct HouseholdCycle;
struct FoodPurchases;
struct CompletedLifeDay;
struct EconomicCycle;
struct EconomyDay;

struct LocalPrimaryInputLimits {
    ActorId seller;
    ProductId product;
    std::map<ActorId, Quantity> maximum_by_buyer;
};

// Explicit in-memory research switches. All-off is the production default.
struct LocalOrderTrial {
    bool reverse_job_seekers = false;
    bool reverse_household_buyers = false;
    bool reverse_equal_price_inputs = false;
    bool reverse_input_buyers = false;
    std::optional<LocalPrimaryInputLimits> input_limits{};
    bool active() const noexcept {
        return reverse_job_seekers || reverse_household_buyers || reverse_equal_price_inputs ||
            reverse_input_buyers || input_limits.has_value();
    }
};
}

class Market;

// Runtime ownership adapter. Initial legacy fields are imported once; after
// binding they are not read as balances or synchronized as a second ledger.
class RuntimeGoods {
public:
    RuntimeGoods(std::shared_ptr<const economy::ActorRegistry> registry, economy::GoodsSetup setup,
                 std::map<std::string, economy::ProductId> products,
                 std::map<economy::AccountId, economy::Money> cash = {}, economy::FiscalSetup fiscal = {},
                 economy::circulation::LocalOrderTrial trial = {})
        : registry_owner_(std::move(registry)), registry_(requireRegistry(registry_owner_)), products_(std::move(products)), food_units_(setup.food_units),
          service_(registry_, cash, {}, setup, fiscal), local_order_trial_(trial) {
        validateProducts(setup.products);
        initial_cash_ = service_.totalCash();
    }
    RuntimeGoods(const economy::ActorRegistry& registry, economy::GoodsSetup setup,
                 std::map<std::string, economy::ProductId> products,
                 std::map<economy::AccountId, economy::Money> cash = {}, economy::FiscalSetup fiscal = {},
                 economy::circulation::LocalOrderTrial trial = {})
        : registry_(registry), products_(std::move(products)), food_units_(setup.food_units),
          service_(registry, cash, {}, setup, fiscal), local_order_trial_(trial) {
        validateProducts(setup.products);
        initial_cash_ = service_.totalCash();
    }
    void startJournal(std::shared_ptr<economy::SettlementJournal> journal, const std::string& scenario) {
        if (local_order_trial_.active()) throw std::invalid_argument("local order trial cannot write a standard journal");
        service_.startJournal(std::move(journal), scenario);
    }
    void enableDecisions(const std::string& run_id, const std::string& config_hash);
    void beginDecisionDay(std::uint64_t day);
    bool drivesDecisions() const noexcept { return static_cast<bool>(decision_driver_); }
    std::vector<economy::ActorId> decisionOrder(unsigned phase, std::vector<economy::ActorId> actors);
    economy::DecisionExecution choose(const economy::DecisionRequest& request, const economy::IDecisionPolicy& policy);
    economy::DecisionExecution choose(const economy::DecisionRequest& request, const economy::DecisionResponse& response);
    economy::GameTime nextDecisionTime(unsigned phase) { return economy::GameTime(day_, phase, ++sequence_); }
    const economy::SettlementService& ledger() const noexcept { return service_; }
    bool hasStagedVillageClosing() const noexcept { return pending_village_.has_value(); }
    void stageVillageClosing(economy::CommittedVillageData data) {
        if (pending_village_ || data.effective_day != day_ + 1) throw std::invalid_argument("invalid next village day");
        pending_village_.emplace(std::move(data));
    }
    void beginDay(std::uint64_t day) { service_.beginDay(day); }
    void commitDay(std::uint64_t day, economy::CommittedDayData data = {}) {
        addClosingData(day, data);
        service_.commitDay(day, std::move(data));
        pending_life_.clear();
        pending_economy_.reset();
        pending_village_.reset();
    }
    void journalDayStarted(std::uint64_t day) { service_.journalDayStarted(day); }
    void journalDayCommitted(std::uint64_t day, economy::CommittedDayData data) {
        addClosingData(day, data);
        service_.journalDayCommitted(day, std::move(data));
        pending_life_.clear();
        pending_economy_.reset();
        pending_village_.reset();
    }
private:
    void addClosingData(std::uint64_t day, economy::CommittedDayData& data) const {
        if (!pending_life_.empty()) {
            if (day != day_ || !data.life.empty()) throw std::invalid_argument("invalid pending household day");
            data.life = pending_life_;
            for (const auto& [actor, life] : data.life) {
                const auto [at, inserted] = data.next_labor_capacity.emplace(actor, life.next_capacity);
                if (!inserted && !(at->second == life.next_capacity)) {
                    throw std::invalid_argument("household next capacity does not match pending day");
                }
            }
        }
        if (pending_economy_) {
            if (data.economy || day != day_) throw std::invalid_argument("invalid pending economic day");
            data.economy = pending_economy_;
        }
        if (pending_village_) {
            if (data.village || day != day_) throw std::invalid_argument("invalid pending village closing");
            data.village = pending_village_;
        }
    }
public:
    economy::JournalRecovery recoverJournal(economy::JournalReader& reader, const std::string& scenario) {
        if (local_order_trial_.active()) throw std::invalid_argument("local order trial cannot recover a standard journal");
        return service_.recoverJournal(reader, scenario);
    }
    std::int64_t cash(economy::ActorId actor) const {
        return service_.balance(registry_.accountFor(actor).id).value();
    }
    economy::Money inventoryBookValue(economy::ActorId actor,const std::string& product) const {return service_.inventoryBookValue(actor,products_.at(product));}
    economy::AccountingTotals accounting(economy::ActorId actor) const {return service_.accounting(actor);}
    std::vector<economy::AccountingEntry> accountingHistory() const {return service_.accountingHistory();}
    std::vector<economy::CostEntry> costHistory() const {return service_.costHistory();}
    std::int64_t netCashFlow(economy::ActorId actor) const {return service_.netCashFlow(actor);}
    economy::Money paidInCapital(economy::ActorId business) const {return service_.paidInCapital(business);}
    economy::Money workingReserve(economy::ActorId business) const {return service_.workingReserve(business);}
    economy::Money distributionLimit(economy::ActorId business) const {return service_.distributionLimit(business,day_);}
    std::vector<economy::CapitalEntry> capitalHistory() const {return service_.capitalHistory();}
    bool contributeCapital(economy::ActorId owner,economy::ActorId business,std::int64_t amount,unsigned phase=6) {
        if(amount<=0)return false;
        return service_.execute(economy::CapitalCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),owner,owner,business,economy::Money(amount)
            }).status==economy::SettlementStatus::Succeeded;
    }
    bool freezeBusinessFinance(economy::ActorId business,std::int64_t reserve,unsigned phase=1) {
        if(reserve<0)return false;
        const auto& record=registry_.actor(business);
        return service_.execute(economy::BusinessFinanceCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),business,record.owner_person_id,economy::Money(reserve)
            }).status==economy::SettlementStatus::Succeeded;
    }
    std::int64_t totalCash() const { return service_.totalCash().value(); }
    std::int64_t initialCash() const { return initial_cash_.value(); }
    bool transfer(economy::ActorId from, economy::ActorId to, std::int64_t amount) {
        if (amount < 0 || from == to) return false;
        try {
            const auto& actor = registry_.actor(from);
            if(actor.kind!=economy::ActorKind::Person || registry_.actor(to).kind==economy::ActorKind::Business)return false;
            const auto controller = actor.kind == economy::ActorKind::Person
                ? std::optional<economy::ActorId>(from) : actor.owner_person_id;
            const auto source = registry_.accountFor(from).id;
            const auto recipient = registry_.accountFor(to).id;
            if (amount == 0) return actor.active && registry_.actor(to).active;
            const economy::CashTransferCommand command{economy::CommandId(++command_),
                std::string(64, 'a'), service_.stateVersion(), economy::GameTime(day_, 6, ++sequence_),
                from, controller, source, {{recipient, economy::Money(amount)}}, {}};
            return service_.execute(command).status == economy::SettlementStatus::Succeeded;
        } catch (const std::out_of_range&) { return false; }
    }
    bool transferMany(economy::ActorId from,
                      const std::vector<std::pair<economy::ActorId,std::int64_t>>& recipients) {
        if (recipients.empty()) return false;
        try {
            std::vector<economy::CashPayment> payments;
            for (const auto& row : recipients) {
                if (row.second <= 0) return false;
                payments.push_back({registry_.accountFor(row.first).id, economy::Money(row.second)});
            }
            const auto& actor=registry_.actor(from);
            const auto controller=actor.kind==economy::ActorKind::Person
                ? std::optional<economy::ActorId>(from):actor.owner_person_id;
            const economy::CashTransferCommand command{economy::CommandId(++command_),
                std::string(64,'a'),service_.stateVersion(),economy::GameTime(day_,6,++sequence_),
                from,controller,registry_.accountFor(from).id,payments,{}};
            return service_.execute(command).status==economy::SettlementStatus::Succeeded;
        } catch(const std::out_of_range&) { return false; }
    }
    bool isRetailer(economy::ActorId actor) const {
        try { return registry_.store(registry_.storeFor(actor)).active; }
        catch(const std::out_of_range&) { return false; }
    }
    economy::TradeChannel channelFor(economy::ActorId buyer, economy::ActorId seller) const {
        const auto kind=registry_.actor(buyer).kind;
        if(kind==economy::ActorKind::Person)
            return isRetailer(seller)?economy::TradeChannel::Retail:economy::TradeChannel::Wholesale;
        return isRetailer(buyer)?economy::TradeChannel::Wholesale:economy::TradeChannel::ProducerInput;
    }
    std::optional<economy::Quote> offerFor(economy::ActorId buyer, economy::ActorId seller,
                                         const std::string& product) const {
        return service_.findQuote(seller,products_.at(product),day_,channelFor(buyer,seller));
    }
    economy::Quote publishOffer(economy::ActorId seller, const std::string& product,
                               std::int64_t unit_price, economy::TradeChannel channel,
                               std::uint64_t price_version) {
        std::optional<economy::StoreId> store;
        try { store=registry_.storeFor(seller); } catch(const std::out_of_range&) {}
        return service_.publishQuote(seller,products_.at(product),economy::Money(unit_price),day_,price_version,channel,store);
    }
    economy::Quote ensureOffer(economy::ActorId buyer, economy::ActorId seller,
                              const std::string& product, std::int64_t reference_price) {
        if(const auto quote=offerFor(buyer,seller,product)) return *quote;
        return publishOffer(seller,product,reference_price,channelFor(buyer,seller),day_);
    }
    economy::SettlementResult trade(economy::ActorId buyer, const economy::Quote& quote,
                                     std::int64_t quantity, std::int64_t max_payment, bool allow_partial=false,
                                     unsigned int phase=6) {
        const auto& actor=registry_.actor(buyer);
        const auto controller=actor.kind==economy::ActorKind::Person
            ? std::optional<economy::ActorId>(buyer):actor.owner_person_id;
        const economy::TradeCommand command{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),buyer,controller,
            quote.id,quote.price_version,economy::Quantity(quantity),economy::Money(max_payment),allow_partial};
        const auto result=service_.execute(command);
        last_trade_result_=result;
        return result;
    }
    // Retained adapter: callers must use an already published immutable quote.
    // cost is a payment ceiling, never permission to set the seller's price.
    bool purchase(economy::ActorId buyer, economy::ActorId seller, const std::string& product,
                  std::int64_t quantity, std::int64_t cost) {
        if(quantity<=0 || cost<=0) return false;
        const auto quote=offerFor(buyer,seller,product);
        if(!quote) return false;
        if(const auto intent=purchaseIntent(buyer,product))
            return placeOrder(buyer,intent->id,*quote,quantity,cost).status==economy::SettlementStatus::Succeeded;
        return trade(buyer,*quote,quantity,cost).status==economy::SettlementStatus::Succeeded;
    }
    bool isFood(const std::string& product) const {
        const auto it=products_.find(product);
        return it!=products_.end() && food_units_.count(it->second);
    }
    economy::SettlementResult openFoodIntent(economy::ActorId actor,std::int64_t need,
                                              std::int64_t budget,std::int64_t max_units,
                                              unsigned int phase=6) {
        const economy::FoodIntentCommand command{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),actor,actor,
            economy::Quantity(need),economy::Money(budget),economy::Quantity(max_units)};
        return service_.execute(command);
    }
    economy::SettlementResult openProductIntent(economy::ActorId actor,const std::string& product,std::int64_t need,
                                                 std::int64_t budget,std::int64_t max_units) {
        const auto& record=registry_.actor(actor);
        const auto controller=record.kind==economy::ActorKind::Person?std::optional<economy::ActorId>(actor):record.owner_person_id;
        return service_.execute(economy::ProductIntentCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,6,++sequence_),actor,controller,
            economy::Quantity(need),economy::Money(budget),economy::Quantity(max_units),products_.at(product)});
    }
    std::optional<economy::PurchaseIntent> purchaseIntent(economy::ActorId actor,const std::string& product) const {
        if(isFood(product)) if(const auto food=foodIntent(actor)) return food;
        const auto found=products_.find(product);
        return found==products_.end()?std::nullopt:service_.productIntent(actor,day_,found->second);
    }
    std::optional<economy::PurchaseIntent> foodIntent(economy::ActorId actor) const { return service_.foodIntent(actor,day_); }
    economy::PurchaseIntent intent(economy::IntentId id) const {return service_.intent(id);}
    economy::PurchaseOrder order(economy::OrderId id) const {return service_.order(id);}
    std::int64_t foodDemand(economy::IntentId id) const {return service_.foodDemand(id).value();}
    std::int64_t intentProductDemand(const std::string& product) const {
        const auto found=products_.find(product);
        return found==products_.end()?0:service_.productDemand(found->second,day_).value();
    }
    economy::SettlementResult placeOrder(economy::ActorId actor,economy::IntentId intent_id,
            const economy::Quote& quote,std::int64_t quantity,std::int64_t cap,bool partial=false,
            unsigned int phase=6) {
        const auto intent=service_.intent(intent_id);
        const auto& record=registry_.actor(actor);
        const auto controller=record.kind==economy::ActorKind::Person?std::optional<economy::ActorId>(actor):record.owner_person_id;
        const economy::PurchaseOrderCommand command{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),actor,controller,quote.id,quote.price_version,
            economy::Quantity(quantity),economy::Money(cap),partial,intent_id,intent.revision};
        const auto result=service_.execute(command);last_trade_result_=result;return result;
    }
    economy::SettlementResult cancelOrder(economy::ActorId actor,economy::OrderId order) {
        const auto& record=registry_.actor(actor);
        const auto controller=record.kind==economy::ActorKind::Person?std::optional<economy::ActorId>(actor):record.owner_person_id;
        return service_.execute(economy::CancelPurchaseOrderCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,6,++sequence_),actor,controller,order});
    }
    std::vector<economy::PurchaseOrderHistoryEntry> orderHistory() const {return service_.orderHistory();}
    std::optional<economy::SettlementResult> lastTradeResult() const { return last_trade_result_; }
    std::vector<economy::TradeRecord> trades() const { return service_.trades(); }
    bool isActiveBusiness(economy::ActorId actor) const {
        const auto& record = registry_.actor(actor);
        return record.active && record.kind == economy::ActorKind::Business;
    }
    void validateActor(economy::ActorId actor, economy::ActorKind kind) const {
        const auto& record = registry_.actor(actor);
        if (!record.active || record.kind != kind ||
            registry_.accountFor(actor).owner_actor_id != actor) {
            throw std::invalid_argument("runtime actor kind, activity or account mismatch");
        }
    }
    std::uint64_t currentDay() const noexcept { return day_; }
    void beginDay() {
        if (day_ == static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            throw std::overflow_error("runtime day exhausted");
        ++day_; sequence_ = 0;
        const auto advanced=service_.execute(economy::LaborDayCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,1,++sequence_),registry_.institution(economy::ActorKind::Government),{},
            economy::LaborDayAction::Advance,{}});
        if(advanced.status!=economy::SettlementStatus::Succeeded)throw std::runtime_error("labor day advance rejected");
        const auto loans = service_.loans();
        if (!loans.empty()) {
            const auto lender = loans.front().lender;
            const economy::LoanAccrualCommand command{economy::CommandId(++command_),std::string(64,'a'),
                service_.stateVersion(),economy::GameTime(day_,1,++sequence_),lender,{}};
            if (service_.execute(command).status != economy::SettlementStatus::Succeeded)
                throw std::runtime_error("daily loan interest accrual rejected");
        }
    }
    std::int64_t taxBasisPoints() const noexcept {return service_.taxBasisPoints();}
    economy::IncomeTaxState incomeTax(economy::ActorId person) const {return service_.incomeTax(person);}
    std::vector<economy::IncomeEntry> incomeHistory() const {return service_.incomeHistory();}
    std::vector<economy::SpendingEntry> spendingHistory() const {return service_.spendingHistory();}
    std::optional<economy::GovernmentBudget> governmentBudget() const {return service_.governmentBudget(day_);}
    bool freezeGovernmentBudget(std::int64_t limit,const std::vector<economy::SpendingRequest>& requests) {
        if(limit<0)return false;
        return service_.execute(economy::GovernmentBudgetCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,1,++sequence_),registry_.institution(economy::ActorKind::Government),{},
            economy::Money(limit),requests}).status==economy::SettlementStatus::Succeeded;
    }
    bool spendGovernmentBudget() {
        return service_.execute(economy::GovernmentSpendCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,2,++sequence_),registry_.institution(economy::ActorKind::Government),{}
            }).status==economy::SettlementStatus::Succeeded;
    }
    bool payDistribution(economy::ActorId business,std::int64_t gross) {
        const auto& record=registry_.actor(business);
        if(!record.owner_person_id || gross<=0)return false;
        return service_.execute(economy::IncomePaymentCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,11,++sequence_),business,record.owner_person_id,
            *record.owner_person_id,economy::Money(gross)}).status==economy::SettlementStatus::Succeeded;
    }
    bool startLaborDay(const std::map<economy::ActorId,economy::Quantity>& capacity) {
        return service_.execute(economy::LaborDayCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,1,++sequence_),registry_.institution(economy::ActorKind::Government),{},
            economy::LaborDayAction::SetCapacity,capacity}).status==economy::SettlementStatus::Succeeded;
    }
    void closeLaborDay() {
        const auto result=service_.execute(economy::LaborDayCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,12,++sequence_),registry_.institution(economy::ActorKind::Government),{},
            economy::LaborDayAction::Close,{}});
        if(result.status!=economy::SettlementStatus::Succeeded)throw std::runtime_error("labor day close rejected");
    }
    bool grantLabor(economy::ActorId employer,economy::ActorId worker,std::int64_t units,std::int64_t wage,unsigned int phase=6) {
        if(units<=0 || wage<0)return false;
        const auto& record=registry_.actor(employer);
        return service_.execute(economy::EmploymentCommand{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),employer,record.owner_person_id,
            worker,economy::Quantity(units),economy::Money(wage)}).status==economy::SettlementStatus::Succeeded;
    }
    void validateProcurementCycle(const economy::circulation::ProcurementCycle& cycle, std::uint64_t day,
        const std::set<economy::ActorId>& participating_businesses) const;
    void openProcurementQuotes(const economy::circulation::ProcurementCycle& cycle);
    economy::circulation::ProcurementResult procureInputs(const economy::circulation::ProcurementCycle& cycle,
        const economy::circulation::ProcurementPlan& plan);
    void validateMerchantCycle(const economy::circulation::MerchantRestockCycle& cycle, std::uint64_t day,
        const std::set<economy::ActorId>& businesses) const;
    void openWholesaleQuotes(const economy::circulation::MerchantRestockCycle& cycle);
    economy::circulation::MerchantRestockResult restockMerchant(const economy::circulation::MerchantRestockCycle& cycle,
        economy::ActorId merchant, const Market& market);
    std::optional<economy::MerchantHandling> merchantHandling(economy::ActorId merchant, std::uint64_t day) const {
        return service_.merchantHandling(merchant, day);
    }
    void validateHouseholdCycle(const economy::circulation::HouseholdCycle& cycle, std::uint64_t day,
        const std::map<economy::ActorId, economy::Quantity>& capacities,
        const std::set<economy::ActorId>& businesses) const;
    void openRetailQuotes(const economy::circulation::HouseholdCycle& cycle);
    economy::circulation::FoodPurchases buyHouseholdFood(const economy::circulation::HouseholdCycle& cycle,
        economy::ActorId person, const std::optional<std::set<economy::ActorId>>& idle_sellers = std::nullopt);
    void validateEconomicCycle(const economy::circulation::EconomicCycle& cycle, std::uint64_t day,
        const std::set<economy::ActorId>& businesses) const;
    economy::circulation::EconomyDay observeEconomyDay(const economy::circulation::EconomicCycle& cycle,
        const std::map<economy::ActorId, economy::circulation::FoodPurchases>& purchases,
        const std::map<economy::ActorId, economy::circulation::CompletedLifeDay>& meals,
        const economy::circulation::HouseholdCycle& household,
        const std::map<economy::ActorId, economy::circulation::ProcurementResult>* procurement = nullptr) const;
    economy::circulation::CompletedLifeDay eatHouseholdMeal(const economy::circulation::HouseholdCycle& cycle,
        economy::ActorId person);
    void recordEconomicDay(const economy::circulation::EconomyDay& day);
    void recordHouseholdDay(const std::map<economy::ActorId, economy::circulation::CompletedLifeDay>& meals);
    void completePublicWork();
    void validateEmploymentPlan(const economy::circulation::EmploymentPlan& plan, std::uint64_t day,
        const std::map<economy::ActorId, economy::Quantity>& capacities) const;
    std::map<economy::ActorId, economy::circulation::OpenJobs> runEmploymentPhase(
        const economy::circulation::EmploymentPlan& plan,
        const std::map<economy::ActorId, economy::Quantity>& capacities);
    economy::circulation::EmploymentDay summarizeEmployment(
        const economy::circulation::EmploymentPlan& plan,
        const std::map<economy::ActorId, economy::Quantity>& capacities,
        const std::map<economy::ActorId, economy::circulation::OpenJobs>& postings) const;
    bool ownerWork(economy::ActorId employer,std::int64_t units=1,unsigned int phase=6) {
        const auto& record=registry_.actor(employer);
        return record.owner_person_id && grantLabor(employer,*record.owner_person_id,units,0,phase);
    }
    bool hasPrimaryProduction(economy::ActorId actor) const noexcept { return service_.hasPrimaryProduction(actor); }
    bool hasProcessingProduction(economy::ActorId actor) const noexcept { return service_.hasProcessingProduction(actor); }
    economy::Quantity validateProcessingPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
                                const std::string& product) const;
    economy::DatedProductionPlan producePlannedProcessing(const economy::circulation::BusinessPlan& plan,
        const std::string& run, const std::string& config_hash);
    economy::Quantity validatePrimaryPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
                             const std::string& product) const;
    economy::PrimaryProductionPlan producePlannedPrimary(const economy::circulation::BusinessPlan& plan,
        const std::string& run, const std::string& config_hash);
    std::int64_t availableLabor(economy::ActorId employer) const {return service_.availableLabor(employer).value();}
    std::int64_t remainingCapacity(economy::ActorId worker) const {return service_.remainingCapacity(worker).value();}
    std::vector<economy::LaborSlot> laborSlots() const {return service_.laborSlots();}
    std::vector<economy::LaborEntry> laborHistory() const {return service_.laborHistory();}
    bool isEmployer(economy::ActorId actor) const {
        const auto kind=registry_.actor(actor).kind;
        return kind==economy::ActorKind::Business || kind==economy::ActorKind::Government;
    }
    bool originateLoan(economy::ActorId lender, economy::ActorId borrower, std::int64_t amount,
                       std::int64_t rate_basis_points, std::int64_t grace_days = 7,
                       unsigned int phase = 6) {
        if (amount <= 0 || rate_basis_points < 0 || grace_days < 0) return false;
        const economy::LoanOriginationCommand command{economy::CommandId(++command_),std::string(64,'a'),
            service_.stateVersion(),economy::GameTime(day_,phase,++sequence_),lender,{},borrower,
            economy::Money(amount),rate_basis_points,grace_days};
        return service_.execute(command).status == economy::SettlementStatus::Succeeded;
    }
    void repayDueLoans() {
        std::set<economy::ActorId> borrowers;
        for (const auto& loan : service_.loans()) if (loan.state != economy::LoanState::Repaid &&
            loan.state != economy::LoanState::WrittenOff && day_ >= loan.due_day) borrowers.insert(loan.borrower);
        for (const auto borrower : borrowers) {
            const auto& actor=registry_.actor(borrower);
            const auto controller=actor.kind==economy::ActorKind::Person
                ? std::optional<economy::ActorId>(borrower) : actor.owner_person_id;
            const economy::LoanRepaymentCommand command{economy::CommandId(++command_),std::string(64,'a'),
                service_.stateVersion(),economy::GameTime(day_,10,++sequence_),borrower,controller};
            if (service_.execute(command).status != economy::SettlementStatus::Succeeded)
                throw std::runtime_error("daily loan repayment rejected");
        }
    }
    std::vector<economy::LoanRecord> loans() const { return service_.loans(); }
    std::vector<economy::LoanEntry> loanHistory() const { return service_.loanHistory(); }
    std::int64_t balance(economy::ActorId actor, const std::string& product) const {
        return service_.goodsBalance(actor, products_.at(product)).value();
    }
    bool move(economy::ActorId actor, const std::string& product, std::int64_t amount,
              economy::GoodsFlowKind kind, std::optional<economy::ActorId> to = {},
              unsigned int phase = 6) {
        const auto& record = registry_.actor(actor);
        const auto controller = record.kind == economy::ActorKind::Person
            ? std::optional<economy::ActorId>(actor) : record.owner_person_id;
        const auto sequence = ++sequence_;
        const economy::GoodsFlowCommand command{economy::CommandId(++command_),
            std::string(64, 'a'), service_.stateVersion(), economy::GameTime(day_, phase, sequence),
            actor, controller, kind, products_.at(product), economy::Quantity(amount), to};
        return service_.execute(command).status == economy::SettlementStatus::Succeeded;
    }
    bool process(economy::ActorId actor, const std::string& recipe, std::int64_t batches) {
        const auto& record = registry_.actor(actor);
        const economy::GoodsProcessingCommand command{economy::CommandId(++command_),
            std::string(64, 'a'), service_.stateVersion(), economy::GameTime(day_, 6, ++sequence_),
            actor, record.owner_person_id, recipe, economy::Quantity(batches)};
        return service_.execute(command).status == economy::SettlementStatus::Succeeded;
    }
    std::vector<economy::ToolRecord> tools() const { return service_.tools(); }
    std::vector<economy::ToolEntry> toolHistory() const { return service_.toolHistory(); }
    bool operateTool(economy::ActorId owner, economy::ToolId id, economy::ToolAction action,
                     std::int64_t wear = 0) {
        if (wear < 0) return false;
        const auto& actor = registry_.actor(owner);
        const auto controller = actor.kind == economy::ActorKind::Person
            ? std::optional<economy::ActorId>(owner) : actor.owner_person_id;
        return service_.execute(economy::ToolCommand{economy::CommandId(++command_), std::string(64,'a'),
            service_.stateVersion(), economy::GameTime(day_,6,++sequence_), owner, controller,
            id, action, economy::Quantity(wear)}).status == economy::SettlementStatus::Succeeded;
    }
    bool audit() const { return service_.auditConservation(); }
    std::vector<economy::GoodsEntry> history() const { return service_.goodsHistory(); }
private:
    std::shared_ptr<economy::DecisionDriver> decision_driver_;
    std::map<economy::ActorId, economy::CommittedLifeData> pending_life_;
    std::optional<economy::CommittedEconomyData> pending_economy_;
    std::optional<economy::CommittedVillageData> pending_village_;
    economy::Quantity validateProductionPlan(const economy::circulation::BusinessPlan& plan, std::uint64_t day,
        const std::string& product, const economy::DatedProductionRule& rule) const;
    economy::DatedProductionPlan producePlanned(const economy::circulation::BusinessPlan& plan,
        economy::DatedProductionPlan available, unsigned phase, const std::string& run, const std::string& config_hash);
    void validateProducts(const std::set<economy::ProductId>& catalog) const {
        std::set<economy::ProductId> used;
        for (const auto& row : products_) {
            if (row.first.empty() || !catalog.count(row.second) || !used.insert(row.second).second)
                throw std::invalid_argument("product names must uniquely cover catalog IDs");
        }
        if (used != catalog) throw std::invalid_argument("product catalog name missing");
    }
    static const economy::ActorRegistry& requireRegistry(
            const std::shared_ptr<const economy::ActorRegistry>& registry) {
        if (!registry) throw std::invalid_argument("goods registry must not be null");
        return *registry;
    }
    std::shared_ptr<const economy::ActorRegistry> registry_owner_;
    const economy::ActorRegistry& registry_;
    std::map<std::string, economy::ProductId> products_;
    const std::map<economy::ProductId,economy::Quantity> food_units_;
    economy::SettlementService service_;
    const economy::circulation::LocalOrderTrial local_order_trial_;
    economy::Money initial_cash_{0};
    std::optional<economy::SettlementResult> last_trade_result_;
    std::uint64_t day_ = 0, sequence_ = 0, command_ = 0;
};
