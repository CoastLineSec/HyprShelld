#pragma once

#include <chrono>

namespace HyprShelld::Searchd {

// One finite monotonic budget is created by the crawler for each authorized
// file and shared by every enabled extractor. The public constructor is also a
// deterministic test seam: callers can supply an already-expired time point.
class ExtractionDeadline final {
public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  explicit constexpr ExtractionDeadline(const TimePoint deadline)
      : deadline_(deadline) {}

  [[nodiscard]] static ExtractionDeadline
  after(const Clock::duration duration) {
    return ExtractionDeadline(Clock::now() + duration);
  }

  [[nodiscard]] static constexpr ExtractionDeadline unlimited() {
    return ExtractionDeadline(TimePoint::max());
  }

  [[nodiscard]] bool expired() const { return Clock::now() >= deadline_; }

private:
  TimePoint deadline_;
};

inline constexpr auto filesystemExtractionTimeBudget =
    std::chrono::milliseconds(2'000);

} // namespace HyprShelld::Searchd
