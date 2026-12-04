#pragma once

#include "machine.h"

namespace matnes {
// Source compatibility for A1/A5 and existing diagnostic clients. This is the
// same Machine, not a second CPU-only execution path or separately owned clock.
using NromMachine = Machine;
} // namespace matnes
