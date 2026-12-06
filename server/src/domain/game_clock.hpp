#pragma once
// Chess clock with increment. All times are injected, never read from the system.
#include <algorithm>
#include <cstdint>
#include <optional>

#include "domain/types.hpp"

namespace kc {

struct TimeControl {
  int64_t baseMs = 0;       // 0 = untimed
  int64_t incrementMs = 0;
  bool untimed() const { return baseMs == 0; }
};

class GameClock {
 public:
  explicit GameClock(TimeControl tc = {}) : tc_(tc), remaining_{tc.baseMs, tc.baseMs} {}

  const TimeControl& control() const { return tc_; }
  bool running() const { return running_; }
  Color turn() const { return turn_; }

  void start(Color toMove, int64_t nowMs) {
    if (tc_.untimed()) return;
    running_ = true;
    turn_ = toMove;
    turnStart_ = nowMs;
  }

  int64_t remaining(Color c, int64_t nowMs) const {
    if (tc_.untimed()) return 0;
    int64_t r = remaining_[idx(c)];
    if (running_ && c == turn_) r -= std::max<int64_t>(0, nowMs - turnStart_);
    return std::max<int64_t>(0, r);
  }

  // The player to move has no time left.
  std::optional<Color> flagged(int64_t nowMs) const {
    if (tc_.untimed() || !running_) return std::nullopt;
    if (remaining(turn_, nowMs) <= 0) return turn_;
    return std::nullopt;
  }

  // Charge elapsed time to `mover`, add the increment, hand the clock to the opponent.
  void onMove(Color mover, int64_t nowMs) {
    if (tc_.untimed() || !running_) return;
    remaining_[idx(mover)] = remaining(mover, nowMs) + tc_.incrementMs;
    turn_ = opposite(mover);
    turnStart_ = nowMs;
  }

  void stop(int64_t nowMs) {
    if (!running_) return;
    remaining_[idx(turn_)] = remaining(turn_, nowMs);
    running_ = false;
  }

 private:
  TimeControl tc_;
  int64_t remaining_[2];
  bool running_ = false;
  Color turn_ = Color::White;
  int64_t turnStart_ = 0;
};

}  // namespace kc
