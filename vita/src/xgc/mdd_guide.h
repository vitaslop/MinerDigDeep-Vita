// FW: the collection's Xbox 360 Guide over a native (non-transpiled) vitaGL game. Does nothing outside the collection.
#pragma once
namespace mdd_guide {
enum { NONE, HOME, TURN_OFF };
// Call once per frame right before vglSwapBuffers. While the Guide is up it loops here, so the game is paused.
// Returns HOME/TURN_OFF when the player chose to leave; *pausedUs = time spent paused (take it out of the frame clock).
#ifdef __vita__
int frame(unsigned long long* pausedUs);
#else
inline int frame(unsigned long long* pausedUs) { *pausedUs = 0; return NONE; }   // host tests
#endif
}
