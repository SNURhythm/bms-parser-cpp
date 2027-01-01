#pragma once

#include "Chart.h"
#include <map>
#include <utility>
#include <vector>

namespace bms_parser::detail {
// Shared by the text and bmson readers. Each observation describes a completed bar.
class PrepMeter {
public:
  void observe(int measureIdx, double scale, long long measureDuration,
               bool explicitSectionRate, int timelineCount, bool measureHasAudibleContent);
  void apply(ChartMeta &meta);

private:
  static int tripleTimelineCandidate(int timelineCount) {
    if (timelineCount >= 6) {
      return 6;
    }
    if (timelineCount == 3) {
      return 3;
    }
    return 0;
  }

  struct OpeningTripleCandidateTracker {
    enum class State {
      Searching,
      CountingRun,
      Finalized,
    };

    static constexpr int MinTimelineSignalMeasures = 4;

    State state = State::Searching;
    int threeTimelineMeasures = 0;
    int sixTimelineMeasures = 0;
    int signalMeasures = 0;
    int candidate = 0;
    bool pairedTripleLeadIn = false;
    bool previousExplicitSix = false;
    bool secondPreviousExplicitSix = false;

    void observe(int measureIdx, int beats, bool explicitSectionRate,
                 bool hasPrepTimingContent, int prepTimingTimelineCount) {
      const bool explicitSix = explicitSectionRate && beats == 6;
      if (state == State::CountingRun &&
          !(explicitSectionRate && hasPrepTimingContent && beats == 3)) {
        finalizeRun();
      }

      if (state == State::Searching && measureIdx > 0) {
        if (!explicitSectionRate && !hasPrepTimingContent) {
          rememberExplicitSix(explicitSix);
          return;
        }
        if (!hasPrepTimingContent) {
          rememberExplicitSix(explicitSix);
          return;
        }
        if (!explicitSectionRate || beats != 3) {
          if (explicitSix && previousExplicitSix) {
            rememberExplicitSix(explicitSix);
            return;
          }
          state = State::Finalized;
          rememberExplicitSix(explicitSix);
          return;
        }

        state = State::CountingRun;
        pairedTripleLeadIn = previousExplicitSix && secondPreviousExplicitSix;
      }

      if (state == State::CountingRun) {
        addTimelineSignal(prepTimingTimelineCount);
      }

      rememberExplicitSix(explicitSix);
    }

    void finalize() {
      if (state == State::CountingRun) {
        finalizeRun();
      }
    }

  private:
    void addTimelineSignal(int timelineCount) {
      const int timelineCandidate = tripleTimelineCandidate(timelineCount);
      if (timelineCandidate == 3) {
        ++threeTimelineMeasures;
        ++signalMeasures;
      } else if (timelineCandidate == 6) {
        ++sixTimelineMeasures;
        ++signalMeasures;
      }
    }

    void finalizeRun() {
      if (signalMeasures < MinTimelineSignalMeasures) {
        candidate = 0;
      } else if (pairedTripleLeadIn) {
        candidate = 3;
      } else if (sixTimelineMeasures > threeTimelineMeasures) {
        candidate = 6;
      } else if (threeTimelineMeasures > sixTimelineMeasures) {
        candidate = 3;
      } else {
        candidate = 0;
      }
      state = State::Finalized;
    }

    void rememberExplicitSix(bool explicitSix) {
      secondPreviousExplicitSix = previousExplicitSix;
      previousExplicitSix = explicitSix;
    }
  };

  std::map<int, long long> weightedBeatDurations;
  std::vector<int> weightedBeatOrder;
  struct TempoVotes {
    std::map<double, long long> durations;
    std::vector<double> order;
  };
  // Six clicks on a three-beat grid and six on a six-beat grid have different tempos.
  std::map<std::pair<int, int>, TempoVotes> temposByGridAndClicks;
  int saneSignalMeasures = 0;
  int earlyAudibleMeasures = 0;
  OpeningTripleCandidateTracker openingTripleCandidate;
};
} // namespace bms_parser::detail
