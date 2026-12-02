#include "system/runtime_timeline.h"
#include "system/simulation_options.h"
#include <gtest/gtest.h>
#include <sstream>

TEST(RuntimeTimelineTest, StableActorOrderAndDayBoundarySequences) {
    std::ostringstream first, second;
    RuntimeTimeline a(first, {economy::ActorId(20), economy::ActorId(10)});
    RuntimeTimeline b(second, {economy::ActorId(10), economy::ActorId(20)});
    for (auto* trace : {&a, &b}) {
        EXPECT_EQ(trace->beginDay(1), economy::GameTime(1, 1, 1));
        for(unsigned int phase=1;phase<=12;++phase)
            EXPECT_EQ(trace->enterPhase(1,phase),economy::GameTime(1,phase,phase+1));
        trace->completeDay(1);
        EXPECT_EQ(trace->beginDay(2), economy::GameTime(2, 1, 1));
        for(unsigned int phase=1;phase<=12;++phase)
            EXPECT_EQ(trace->enterPhase(2,phase),economy::GameTime(2,phase,phase+1));
        trace->completeDay(2);
    }
    EXPECT_EQ(first.str(), second.str());
    EXPECT_NE(first.str().find("3,DAY_STARTED,,1,1,1\n4,PHASE_ENTERED,,1,1,2\n"),std::string::npos);
    EXPECT_NE(first.str().find("16,DAY_COMPLETED,,1,12,14\n"),std::string::npos);
    EXPECT_NE(first.str().find("17,DAY_STARTED,,2,1,1\n"),std::string::npos);
    EXPECT_NE(first.str().find("30,DAY_COMPLETED,,2,12,14\n"),std::string::npos);
}

TEST(RuntimeTimelineTest, InvalidLifecycleDoesNotAppendRows) {
    std::ostringstream output;
    RuntimeTimeline trace(output, {});
    const auto header = output.str();
    EXPECT_THROW(trace.beginDay(0), std::invalid_argument);
    EXPECT_THROW(trace.beginDay(2), std::invalid_argument);
    EXPECT_THROW(trace.completeDay(1), std::invalid_argument);
    EXPECT_EQ(output.str(), header);
    trace.beginDay(1);
    const auto opened = output.str();
    EXPECT_THROW(trace.beginDay(2), std::invalid_argument);
    EXPECT_THROW(trace.completeDay(2), std::invalid_argument);
    EXPECT_THROW(trace.completeDay(1), std::invalid_argument);
    EXPECT_THROW(trace.enterPhase(1,2),std::invalid_argument);
    EXPECT_EQ(output.str(), opened);
    for(unsigned int phase=1;phase<=12;++phase) {
        trace.enterPhase(1,phase);
        EXPECT_THROW(trace.enterPhase(1,phase),std::invalid_argument);
    }
    trace.completeDay(1);
    const auto completed = output.str();
    EXPECT_THROW(trace.completeDay(1), std::invalid_argument);
    EXPECT_THROW(trace.beginDay(1), std::invalid_argument);
    EXPECT_EQ(output.str(), completed);
}

TEST(RuntimeTimelineTest, DuplicateActorsAndWriteFailuresAreRejected) {
    std::ostringstream output;
    EXPECT_THROW((RuntimeTimeline(output, {economy::ActorId(1), economy::ActorId(1)})),
                 std::invalid_argument);
    EXPECT_TRUE(output.str().empty());
    RuntimeTimeline trace(output, {});
    trace.beginDay(1);
    const auto before = output.str();
    output.setstate(std::ios::badbit);
    EXPECT_THROW(trace.enterPhase(1,1), std::runtime_error);
    EXPECT_EQ(output.str(), before);
    EXPECT_EQ(before.find("PHASE_ENTERED"), std::string::npos);
}

TEST(RuntimeTimelineTest, DecimalIdsAndTimelineOptionAreExplicit) {
    std::ostringstream output;
    output << std::hex;
    RuntimeTimeline trace(output, {economy::ActorId(20)});
    EXPECT_NE(output.str().find("ACTOR_REGISTERED,20,"), std::string::npos);
    EXPECT_TRUE(parseSimulationOptions({}).timeline_path.empty());
    EXPECT_EQ(parseSimulationOptions({"--timeline", "trace.csv"}).timeline_path, "trace.csv");
    EXPECT_THROW(parseSimulationOptions({"--timeline"}), std::invalid_argument);
    EXPECT_THROW(parseSimulationOptions({"--timeline", ""}), std::invalid_argument);
}
