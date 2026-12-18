#pragma once

// AudioSync: carrying a sample stream between two clocks. A lock-free FIFO that
// reports its fill, a band-limited resampler with a ratio that moves while it
// runs, the rate controller that steers one with the other, simple filters, and
// SyncedStream, which puts them together for a producer at one rate feeding a
// device at another. Built on MakeASound's core alone.

#include "SampleFifo.h"
#include "Resampler.h"
#include "RateController.h"
#include "Filters.h"
#include "SyncedStream.h"
