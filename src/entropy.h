#pragma once

#include <cstddef>

// Shannon entropy of a byte range, normalised to [0, 1] where 1.0 is the
// maximum 8 bits per byte.
//
// Compressed and encrypted data sits near 1.0, English text around 0.5-0.6,
// and runs of padding at 0.0 — which is what makes a column of these worth
// drawing down the side of the screen.
double shannon_entropy(const unsigned char *data, size_t size);
