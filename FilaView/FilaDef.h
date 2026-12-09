#pragma once

#include <cstdint>

namespace fv {

struct Frame {
  uint64_t timeStamp = 0; // Milliseconds from SDL_GetTicks().
  uint64_t frameCount = 0; // Starts at 1.
};

} // namespace fv
