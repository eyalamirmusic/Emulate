#pragma once

#include "DriverRegistry.h"

namespace Emulate
{
// Every board family's registrar in this library, in listing order. A new
// board adds its add<Board>Drivers function here.
eacp::Span<const DriverRegistry::Registrar> getBuiltInRegistrars();

// A registry of every driver this library has.
DriverRegistry makeBuiltInRegistry();

} // namespace Emulate
