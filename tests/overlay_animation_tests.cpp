#include "greenflame_core/overlay_animation.h"

using namespace greenflame::core;

namespace {

// Ticks in microseconds: the 60 ms marquee step, and the ~62.5 ms a 60 ms USER timer
// really fires at (it rounds up to the 15.625 ms clock tick).
constexpr int64_t kStep = 60'000;
constexpr int64_t kTimerPeriod = 62'500;
constexpr int64_t kFramePeriod = 16'000;
constexpr int64_t kOneSecond = 1'000'000;
// A gap well under half a step.
constexpr int64_t kShortGap = 10'000;

} // namespace

// The regression: while the mouse moves, every frame repaints and WM_TIMER never
// comes. Paints alone must keep the animation stepping, at most once per step.
TEST(AnimationStepClock, PaintsWithoutTicksKeepStepping) {
    AnimationStepClock clock;
    clock.Restart(0);
    int steps = 0;
    int64_t last_step = 0;
    for (int64_t now = kFramePeriod; now <= kOneSecond; now += kFramePeriod) {
        if (clock.Step_on_paint(now, kStep)) {
            EXPECT_GE(now - last_step, kStep);
            last_step = now;
            ++steps;
        }
    }
    // One step on the first frame at least 60 ms after the last: every 64 ms here.
    EXPECT_EQ(steps, static_cast<int>(kOneSecond / (4 * kFramePeriod)));
}

TEST(AnimationStepClock, TicksAloneStepOncePerTick) {
    AnimationStepClock clock;
    clock.Restart(0);
    int steps = 0;
    constexpr int tick_count = 100;
    for (int i = 1; i <= tick_count; ++i) {
        if (clock.Step_on_tick(i * kTimerPeriod, kStep)) {
            ++steps;
        }
    }
    EXPECT_EQ(steps, tick_count);
}

// Idle: each tick repaints right away, and that paint must not step again.
TEST(AnimationStepClock, PaintRightAfterTickDoesNotStep) {
    AnimationStepClock clock;
    clock.Restart(0);
    ASSERT_TRUE(clock.Step_on_tick(kTimerPeriod, kStep));
    EXPECT_FALSE(clock.Step_on_paint(kTimerPeriod + kShortGap, kStep));
    EXPECT_TRUE(clock.Step_on_tick(2 * kTimerPeriod, kStep));
}

TEST(AnimationStepClock, TickRightAfterPaintStepDoesNotDoubleStep) {
    AnimationStepClock clock;
    clock.Restart(0);
    ASSERT_TRUE(clock.Step_on_paint(kStep, kStep));
    EXPECT_FALSE(clock.Step_on_tick(kStep + kShortGap, kStep));
    EXPECT_TRUE(clock.Step_on_tick(kStep + kTimerPeriod, kStep));
}

TEST(AnimationStepClock, TickPastHalfAStepAfterPaintSteps) {
    AnimationStepClock clock;
    clock.Restart(0);
    ASSERT_TRUE(clock.Step_on_paint(kStep, kStep));
    EXPECT_FALSE(clock.Step_on_tick(kStep + kStep / 2 - 1, kStep));
    EXPECT_TRUE(clock.Step_on_tick(kStep + kStep / 2, kStep));
}

TEST(AnimationStepClock, RestartDelaysTheNextStep) {
    AnimationStepClock clock;
    clock.Restart(0);
    clock.Restart(kOneSecond);
    EXPECT_FALSE(clock.Step_on_paint(kOneSecond + kStep - 1, kStep));
    EXPECT_TRUE(clock.Step_on_paint(kOneSecond + kStep, kStep));
}

TEST(AnimationStepClock, NonPositiveStepNeverSteps) {
    AnimationStepClock clock;
    clock.Restart(0);
    EXPECT_FALSE(clock.Step_on_paint(kOneSecond, 0));
    EXPECT_FALSE(clock.Step_on_tick(kOneSecond, 0));
    EXPECT_FALSE(clock.Step_on_paint(kOneSecond, -kStep));
    EXPECT_FALSE(clock.Step_on_tick(kOneSecond, -kStep));
}
