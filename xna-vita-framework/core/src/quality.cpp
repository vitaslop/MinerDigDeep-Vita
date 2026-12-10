// FW: perf. See xna/quality.h.
#include <xna/quality.h>

namespace xna {

QualityAdvice QualityAdvisor::Advise(const PerfStats& s) {
    if (s.window >= minFramesDown && (s.onePctLowMs > downAboveMs || s.over25 > 0) && level > 0) {
        ceiling = level;  // this level cannot hold 60 here: never climb back into it
        level--;
        return QualityAdvice::Down;
    }
    const bool work = useWorkTime && s.workWindow > 0;
    const double upMs = work ? s.workOnePctLowMs : s.onePctLowMs;
    if ((work ? s.workWindow : s.window) >= minFramesUp && upMs <= upBelowMs && s.over25 == 0 && level < maxLevel && level + 1 < ceiling) {
        level++;
        return QualityAdvice::Up;
    }
    return QualityAdvice::Hold;
}

}  // namespace xna
