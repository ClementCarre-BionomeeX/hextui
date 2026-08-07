#pragma once

#include <cstddef>
#include <string>

// Best-effort identification of a file from its leading bytes.
//
// Deliberately shallow: it reads a signature, it does not parse. An empty
// string means nothing matched, which is the honest answer far more often
// than a guess would be.
std::string identify_format(const unsigned char *data, size_t size);
