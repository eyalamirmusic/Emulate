#pragma once

// Shared by the Emulate suites: a processor that runs fixed-length fake
// instructions and logs every slice it is given, so scheduler behaviour can be
// checked without a real CPU core.

#include <Emulate/Emulate.h>

#include <functional>
#include <string>

namespace EmulateTestSupport
{
using Emulate::Clock;
using Emulate::Time;

struct SliceRecord
{
    bool operator==(const SliceRecord&) const = default;

    std::string name;
    Time start;
    std::int64_t budget = 0;
    std::int64_t used = 0;
};

using SliceLog = eacp::Vector<SliceRecord>;

class TestProcessor : public Emulate::Processor
{
public:
    TestProcessor(std::string_view name,
                  Clock clock,
                  SliceLog& logToUse,
                  int cyclesPerInstructionToUse = 4)
        : Processor(name, clock)
        , log(logToUse)
        , cyclesPerInstruction(cyclesPerInstructionToUse)
    {
    }

    std::int64_t execute(std::int64_t cycles) override
    {
        auto start = getLocalTime();
        stopRequested = false;
        cyclesIntoSlice = 0;

        while (cyclesIntoSlice < cycles && !stopRequested)
        {
            cyclesIntoSlice += cyclesPerInstruction;
            ++instructions;
            onInstruction();
        }

        auto used = cyclesIntoSlice;
        cyclesIntoSlice = 0;
        log.add({getName(), start, cycles, used});
        return used;
    }

    void stopEarly() noexcept override { stopRequested = true; }

    std::int64_t getCyclesIntoSlice() const noexcept override
    {
        return cyclesIntoSlice;
    }

    void setInputLine(int line, bool asserted) override
    {
        lastLine = line;
        lineAsserted = asserted;
        lineChangedAt = getCurrentTime();
    }

    void reflect(Miro::Reflector& ref) override
    {
        Processor::reflect(ref);
        ref["instructions"](instructions);
    }

    // Called after each fake instruction, with getCurrentTime() already past it.
    std::function<void()> onInstruction = [] {};

    std::int64_t instructions = 0;
    int lastLine = -1;
    bool lineAsserted = false;
    Time lineChangedAt;

private:
    SliceLog& log;
    int cyclesPerInstruction = 4;
    std::int64_t cyclesIntoSlice = 0;
    bool stopRequested = false;
};

} // namespace EmulateTestSupport
