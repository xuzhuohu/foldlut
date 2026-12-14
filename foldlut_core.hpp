/* Integer inference interface. */
#ifndef FOLDLUT_CORE_HPP
#define FOLDLUT_CORE_HPP

#include <cstdint>
#include <string>
#include <vector>

typedef int32_t i32;

static const int SCALE = 4;
static const int CH    = 16;
static const int WIN   = 4;

inline i32 clip(i32 v, i32 a, i32 b) { return v < a ? a : (v > b ? b : v); }
inline i32 shr4(i32 v) { return v >> 4; }  /* floor(v / 16), arithmetic shift */

/* Call once with the supplied weights before using compute(). */
bool load_weights(const std::string& path);

/* Both buffers contain CH signed values. */
void compute(const i32 win[CH], i32 out[CH]);

#endif /* FOLDLUT_CORE_HPP */
