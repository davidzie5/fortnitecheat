#pragma once

namespace gate {

enum class Result { Waiting, Granted };

/// @brief Reset the sequence (used on startup only).
void reset();

/// @brief Draw one frame of the install animation / neon-purple key gate.
Result frame();

} // namespace gate
