#pragma once

namespace greenflame::core {

// Steps a timer-driven animation evenly. WM_TIMER comes only when no input and no
// paint is pending, so it starves while paints keep coming (each mouse move
// repaints). A paint therefore steps once a step is overdue, and a tick right after a
// paint step skips, so the animation never double-steps. Times are monotonic ticks in
// any unit, as long as `now` and `step` share it.
class AnimationStepClock final {
  public:
    void Restart(int64_t now) noexcept { last_step_ = now; }

    // WM_TIMER: step unless a paint stepped less than half a step ago.
    [[nodiscard]] bool Step_on_tick(int64_t now, int64_t step) noexcept {
        return Step_if_due(now, step, step / 2);
    }

    // WM_PAINT: step only when at least one whole step passed since the last step.
    [[nodiscard]] bool Step_on_paint(int64_t now, int64_t step) noexcept {
        return Step_if_due(now, step, step);
    }

  private:
    [[nodiscard]] bool Step_if_due(int64_t now, int64_t step, int64_t due) noexcept {
        if (step <= 0 || now - last_step_ < due) {
            return false;
        }
        last_step_ = now;
        return true;
    }

    int64_t last_step_ = 0;
};

} // namespace greenflame::core
