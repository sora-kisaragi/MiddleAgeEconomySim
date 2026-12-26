#include "agent/personality.h"
#include "core/actor_registry.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <tuple>

using namespace economy;

namespace {
std::string hex(const std::array<std::uint8_t, 32>& digest) {
    std::ostringstream out;
    for (const auto byte : digest) {
        out << std::hex << std::setw(2) << std::setfill('0') << unsigned(byte);
    }
    return out.str();
}
} // namespace

TEST(PersonalityTest, Sha256KnownVectors) {
    EXPECT_EQ(hex(sha256({})), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(hex(sha256({'a', 'b', 'c'})),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(PersonalityTest, Sha256StreamMatchesFixedVectorsAcrossBlocksAndReads) {
    const std::pair<std::size_t, const char*> vectors[] = {
        {0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {55, "463eb28e72f82e0a96c0a4cc53690c571281131f672aa229e0d45ae59b598b59"},
        {56, "da2ae4d6b36748f2a318f23e7ab1dfdf45acdc9d049bd80e59de82a60895f562"},
        {63, "29af2686fd53374a36b0846694cc342177e428d1647515f078784d69cdb9e488"},
        {64, "fdeab9acf3710362bd2658cdc9a29e8f9c757fcf9811603a8c447cd1d9151108"},
        {65, "4bfd2c8b6f1eec7a2afeb48b934ee4b2694182027e6d0fc075074f2fabb31781"},
        {65535, "dda402a2c028f0cbbdbc5c6ebae965eed9c75f71236e7022b0386d3455d5ae2f"},
        {65536, "4b640d85ab3ba30fd02c9fc9db4a8928f416322ad27022ea58a65aaee68a4df2"},
        {65537, "237356e18b503616912abb8ffaed3a72591e397d4ac294c4637917d48a3f529d"},
        {131071, "de222739d6ef744c5fce51179ad6536d9d81e4f36c9694b4750336481f2a2b59"},
    };
    for (const auto& [size, expected] : vectors) {
        SCOPED_TRACE(size);
        std::vector<std::uint8_t> bytes(size);
        for (std::size_t i = 0; i < size; ++i) bytes[i] = static_cast<std::uint8_t>(i % 251);
        std::istringstream input(std::string(bytes.begin(), bytes.end()));
        EXPECT_EQ(hex(sha256(bytes)), expected);
        EXPECT_EQ(hex(sha256Stream(input)), expected);
    }

    std::istringstream failed_input;
    failed_input.setstate(std::ios_base::badbit);
    EXPECT_THROW(sha256Stream(failed_input), std::ios_base::failure);
}

TEST(PersonalityTest, DesignVectorForSeed42AndPerson17) {
    const auto traits = generatePersonality(42, ActorId(17));
    EXPECT_EQ(traits.values(), (std::array<std::uint16_t, 7>{8922, 5419, 1163, 6782, 3688, 7545, 8481}));
}

TEST(PersonalityTest, SamePersonIsIndependentOfEvaluationOrder) {
    const auto initial = generatePersonality(42, ActorId(17));
    const auto other = generatePersonality(42, ActorId(18));
    EXPECT_EQ(generatePersonality(42, ActorId(17)), initial);
    EXPECT_NE(other.values(), initial.values());
    EXPECT_NE(generatePersonality(43, ActorId(17)).values(), initial.values());
    EXPECT_EQ(initial.get(traitFromKey("bread_preference")), 8922);
    EXPECT_THROW(traitFromKey("unknown"), std::invalid_argument);
    EXPECT_THROW(initial.get(static_cast<Trait>(99)), std::invalid_argument);
    EXPECT_THROW(generatePersonality(42, ActorId(0)), std::invalid_argument);
    EXPECT_THROW((Personality({0, 0, 0, 0, 0, 0, 10001})), std::invalid_argument);
}

TEST(PersonalityTest, DiscardedAttemptIsRecordedAndOnlyAdvancesThatTrait) {
    std::vector<PersonalityDraw> draws;
    const auto values = generatePersonality(42, ActorId(261007), &draws);
    ASSERT_GE(draws.size(), 3u);
    EXPECT_EQ(draws[0].trait, Trait::BreadPreference);
    EXPECT_EQ(draws[0].ordinal, 0u);
    EXPECT_EQ(draws[0].raw, 4294961697u);
    EXPECT_FALSE(draws[0].accepted);
    EXPECT_EQ(draws[1].trait, Trait::BreadPreference);
    EXPECT_EQ(draws[1].ordinal, 1u);
    EXPECT_EQ(draws[1].raw, 3557688143u);
    EXPECT_TRUE(draws[1].accepted);
    EXPECT_EQ(draws[2].trait, Trait::CashCaution);
    EXPECT_EQ(draws[2].ordinal, 0u);
    EXPECT_EQ(values.get(Trait::BreadPreference), 2410u);
    EXPECT_EQ(values, generatePersonality(42, ActorId(261007)));
}

TEST(PersonalityTest, SharedDrawKeysMatchAfterReorderingAndInsertingAnotherActor) {
    const auto collect = [](std::initializer_list<std::uint64_t> actors) {
        std::vector<PersonalityDraw> draws;
        for (const auto actor : actors) generatePersonality(42, ActorId(actor), &draws);
        using Key = std::tuple<std::uint64_t, ActorId, Trait, std::uint64_t>;
        std::map<Key, std::pair<std::uint32_t, bool>> result;
        for (const auto& draw : draws) {
            const auto inserted = result.emplace(Key{draw.seed, draw.actor, draw.trait, draw.ordinal},
                                                 std::make_pair(draw.raw, draw.accepted)).second;
            EXPECT_TRUE(inserted);
        }
        return result;
    };
    const auto before = collect({17, 261007});
    const auto after = collect({261007, 18, 17});
    EXPECT_GE(before.size(), 15u);
    EXPECT_GT(after.size(), before.size());
    for (const auto& row : before) {
        const auto found = after.find(row.first);
        ASSERT_NE(found, after.end());
        EXPECT_EQ(found->second, row.second);
    }
    for (const auto& row : after) {
        if (!before.count(row.first)) {
            EXPECT_EQ(std::get<1>(row.first), ActorId(18));
        }
    }
}

TEST(PersonalityTest, RegistrationGeneratesOnlyPersonalityForPeople) {
    std::vector<ActorSpec> specs = {
        {"person:p17", "商人", ActorKind::Person},
        {"business:b4", "店舗", ActorKind::Business, "person:p17", true},
        {"institution:lender", "金貸", ActorKind::Lender},
        {"institution:government", "政府", ActorKind::Government}};
    const auto first = ActorRegistry::fromSpecs(specs, 42);
    std::reverse(specs.begin(), specs.end());
    const auto second = ActorRegistry::fromSpecs(specs, 42);
    const auto& person = first.actorByKey("person:p17");
    ASSERT_TRUE(person.personality.has_value());
    EXPECT_EQ(person.personality.value(), generatePersonality(42, person.id));
    EXPECT_EQ(person.personality, second.actorByKey("person:p17").personality);
    EXPECT_FALSE(first.actorByKey("business:b4").personality.has_value());
}

TEST(PersonalityTest, CoefficientUsesCheckedIntegerArithmetic) {
    EXPECT_EQ(traitCoefficient(2, 12, 5000), 7);
    EXPECT_EQ(traitCoefficient(2, 12, 0), 2);
    EXPECT_EQ(traitCoefficient(2, 12, 10000), 12);
    EXPECT_THROW(traitCoefficient(2, 1, 10), std::invalid_argument);
    EXPECT_THROW(traitCoefficient(0, 1, 10001), std::invalid_argument);
    EXPECT_THROW(traitCoefficient(0, std::numeric_limits<std::int64_t>::max(), 10000),
                 std::overflow_error);
}
