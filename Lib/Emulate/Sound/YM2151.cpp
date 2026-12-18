#include "YM2151.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace Emulate
{
namespace
{
constexpr int testRegister = 0x01;
constexpr int keyOnRegister = 0x08;
constexpr int noiseRegister = 0x0F;
constexpr int timerAHighRegister = 0x10;
constexpr int timerALowRegister = 0x11;
constexpr int timerBRegister = 0x12;
constexpr int timerControlRegister = 0x14;
constexpr int lfoRateRegister = 0x18;
constexpr int lfoDepthRegister = 0x19;
constexpr int controlRegister = 0x1B;

constexpr int connectionBase = 0x20;
constexpr int keyCodeBase = 0x28;
constexpr int keyFractionBase = 0x30;
constexpr int sensitivityBase = 0x38;
constexpr int detuneMultipleBase = 0x40;
constexpr int totalLevelBase = 0x60;
constexpr int attackBase = 0x80;
constexpr int decay1Base = 0xA0;
constexpr int decay2Base = 0xC0;
constexpr int releaseBase = 0xE0;

constexpr std::uint8_t loadA = 0x01;
constexpr std::uint8_t loadB = 0x02;
constexpr std::uint8_t irqEnableA = 0x04;
constexpr std::uint8_t irqEnableB = 0x08;
constexpr std::uint8_t resetFlagA = 0x10;
constexpr std::uint8_t resetFlagB = 0x20;
constexpr std::uint8_t csmMode = 0x80;

constexpr std::uint8_t busyFlag = 0x80;

constexpr int maxAttenuation = 1023;
constexpr std::uint32_t phaseMask = 0xFFFFF;

// Operators in slot order, by algorithm position: M1, M2, C1, C2.
constexpr int m1 = 0;
constexpr int m2 = 1;
constexpr int c1 = 2;
constexpr int c2 = 3;

constexpr int slotOf(int op, int channel)
{
    return op * YM2151::numChannels + channel;
}

// The envelope runs on every third sample.
constexpr int envelopeSamples = 3;

// Samples from a key on or off until the envelope generator acts on it.
constexpr int keyDelay = 1;

// The key code's fraction of an octave: 12 notes of 64 steps.
constexpr int stepsPerOctave = 768;

// DT2's coarse detune in key fraction steps: 0, 600, 781 and 950 cents.
constexpr std::array<int, 4> detune2Steps {0, 384, 500, 608};

// DT1's fine detune in phase steps, by key code (octave and the note's top
// two bits) for DT1 1-3; 5-7 subtract the same amounts.
// clang-format off
constexpr std::array<std::array<std::uint8_t, 32>, 4> detune1Table {{
    {0},
    {0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2,
     2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 8, 8},
    {1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5,
     5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 16, 16, 16},
    {2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7,
     8, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 20, 22, 22, 22, 22},
}};

// The envelope's increments over eight ticks: below rate 48 a 0/1 pattern
// applied every 2^(11 - rate / 4) ticks, from 48 up a pattern of the base
// step (1, 2, 4, 8) and its double applied on every tick.
constexpr std::array<std::array<std::uint8_t, 8>, 4> slowIncrements {{
    {0, 1, 0, 1, 0, 1, 0, 1},
    {0, 1, 0, 1, 1, 1, 0, 1},
    {0, 1, 1, 1, 0, 1, 1, 1},
    {0, 1, 1, 1, 1, 1, 1, 1},
}};

constexpr std::array<std::array<std::uint8_t, 8>, 4> fastIncrements {{
    {1, 1, 1, 1, 1, 1, 1, 1},
    {1, 2, 1, 1, 1, 2, 1, 1},
    {1, 2, 1, 2, 1, 2, 1, 2},
    {2, 2, 1, 2, 2, 2, 1, 2},
}};
// clang-format on

// The 12-bit frequency numbers for the 768 key fractions of an octave, C# to
// C, shifted by the octave into the phase step. A (fraction 512) is 2062: at
// octave 4, 2062 << 4 >> 2 = 8248 phase steps a sample, 439.96 Hz from a
// 3.579545 MHz clock. They follow 2062 * 2^((i - 512) / 768) only to a unit or
// two, so the die's values are listed; each row is a quarter of a note. They
// were read back from the chip's output, one phase step per key fraction (the
// steps at octave 2 are the numbers themselves).
// clang-format off
constexpr std::array<std::uint16_t, stepsPerOctave> frequencyNumbers {
    1299, 1300, 1301, 1302, 1303, 1304, 1305, 1306, 1308, 1309, 1310, 1311, 1313, 1314, 1315, 1316,
    1318, 1319, 1320, 1321, 1322, 1323, 1324, 1325, 1327, 1328, 1329, 1330, 1332, 1333, 1334, 1335,
    1337, 1338, 1339, 1340, 1341, 1342, 1343, 1344, 1346, 1347, 1348, 1349, 1351, 1352, 1353, 1354,
    1356, 1357, 1358, 1359, 1361, 1362, 1363, 1364, 1366, 1367, 1368, 1369, 1371, 1372, 1373, 1374,
    1376, 1377, 1378, 1379, 1381, 1382, 1383, 1384, 1386, 1387, 1388, 1389, 1391, 1392, 1393, 1394,
    1396, 1397, 1398, 1399, 1401, 1402, 1403, 1404, 1406, 1407, 1408, 1409, 1411, 1412, 1413, 1414,
    1416, 1417, 1418, 1419, 1421, 1422, 1423, 1424, 1426, 1427, 1429, 1430, 1431, 1432, 1434, 1435,
    1437, 1438, 1439, 1440, 1442, 1443, 1444, 1445, 1447, 1448, 1449, 1450, 1452, 1453, 1454, 1455,
    1458, 1459, 1460, 1461, 1463, 1464, 1465, 1466, 1468, 1469, 1471, 1472, 1473, 1474, 1476, 1477,
    1479, 1480, 1481, 1482, 1484, 1485, 1486, 1487, 1489, 1490, 1492, 1493, 1494, 1495, 1497, 1498,
    1501, 1502, 1503, 1504, 1506, 1507, 1509, 1510, 1512, 1513, 1514, 1515, 1517, 1518, 1520, 1521,
    1523, 1524, 1525, 1526, 1528, 1529, 1531, 1532, 1534, 1535, 1536, 1537, 1539, 1540, 1542, 1543,
    1545, 1546, 1547, 1548, 1550, 1551, 1553, 1554, 1556, 1557, 1558, 1559, 1561, 1562, 1564, 1565,
    1567, 1568, 1569, 1570, 1572, 1573, 1575, 1576, 1578, 1579, 1580, 1581, 1583, 1584, 1586, 1587,
    1590, 1591, 1592, 1593, 1595, 1596, 1598, 1599, 1601, 1602, 1604, 1605, 1607, 1608, 1609, 1610,
    1613, 1614, 1615, 1616, 1618, 1619, 1621, 1622, 1624, 1625, 1627, 1628, 1630, 1631, 1632, 1633,
    1637, 1638, 1639, 1640, 1642, 1643, 1645, 1646, 1648, 1649, 1651, 1652, 1654, 1655, 1656, 1657,
    1660, 1661, 1663, 1664, 1666, 1667, 1669, 1670, 1672, 1673, 1675, 1676, 1678, 1679, 1681, 1682,
    1685, 1686, 1688, 1689, 1691, 1692, 1694, 1695, 1697, 1698, 1700, 1701, 1703, 1704, 1706, 1707,
    1709, 1710, 1712, 1713, 1715, 1716, 1718, 1719, 1721, 1722, 1724, 1725, 1727, 1728, 1730, 1731,
    1734, 1735, 1737, 1738, 1740, 1741, 1743, 1744, 1746, 1748, 1749, 1751, 1752, 1754, 1755, 1757,
    1759, 1760, 1762, 1763, 1765, 1766, 1768, 1769, 1771, 1773, 1774, 1776, 1777, 1779, 1780, 1782,
    1785, 1786, 1788, 1789, 1791, 1793, 1794, 1796, 1798, 1799, 1801, 1802, 1804, 1806, 1807, 1809,
    1811, 1812, 1814, 1815, 1817, 1819, 1820, 1822, 1824, 1825, 1827, 1828, 1830, 1832, 1833, 1835,
    1837, 1838, 1840, 1841, 1843, 1845, 1846, 1848, 1850, 1851, 1853, 1854, 1856, 1858, 1859, 1861,
    1864, 1865, 1867, 1868, 1870, 1872, 1873, 1875, 1877, 1879, 1880, 1882, 1884, 1885, 1887, 1888,
    1891, 1892, 1894, 1895, 1897, 1899, 1900, 1902, 1904, 1906, 1907, 1909, 1911, 1912, 1914, 1915,
    1918, 1919, 1921, 1923, 1925, 1926, 1928, 1930, 1932, 1933, 1935, 1937, 1939, 1940, 1942, 1944,
    1946, 1947, 1949, 1951, 1953, 1954, 1956, 1958, 1960, 1961, 1963, 1965, 1967, 1968, 1970, 1972,
    1975, 1976, 1978, 1980, 1982, 1983, 1985, 1987, 1989, 1990, 1992, 1994, 1996, 1997, 1999, 2001,
    2003, 2004, 2006, 2008, 2010, 2011, 2013, 2015, 2017, 2019, 2021, 2022, 2024, 2026, 2028, 2029,
    2032, 2033, 2035, 2037, 2039, 2041, 2043, 2044, 2047, 2048, 2050, 2052, 2054, 2056, 2058, 2059,
    2062, 2063, 2065, 2067, 2069, 2071, 2073, 2074, 2077, 2078, 2080, 2082, 2084, 2086, 2088, 2089,
    2092, 2093, 2095, 2097, 2099, 2101, 2103, 2104, 2107, 2108, 2110, 2112, 2114, 2116, 2118, 2119,
    2122, 2123, 2125, 2127, 2129, 2131, 2133, 2134, 2137, 2139, 2141, 2142, 2145, 2146, 2148, 2150,
    2153, 2154, 2156, 2158, 2160, 2162, 2164, 2165, 2168, 2170, 2172, 2173, 2176, 2177, 2179, 2181,
    2185, 2186, 2188, 2190, 2192, 2194, 2196, 2197, 2200, 2202, 2204, 2205, 2208, 2209, 2211, 2213,
    2216, 2218, 2220, 2222, 2223, 2226, 2227, 2230, 2232, 2234, 2236, 2238, 2239, 2242, 2243, 2246,
    2249, 2251, 2253, 2255, 2256, 2259, 2260, 2263, 2265, 2267, 2269, 2271, 2272, 2275, 2276, 2279,
    2281, 2283, 2285, 2287, 2288, 2291, 2292, 2295, 2297, 2299, 2301, 2303, 2304, 2307, 2308, 2311,
    2315, 2317, 2319, 2321, 2322, 2325, 2326, 2329, 2331, 2333, 2335, 2337, 2338, 2341, 2342, 2345,
    2348, 2350, 2352, 2354, 2355, 2358, 2359, 2362, 2364, 2366, 2368, 2370, 2371, 2374, 2375, 2378,
    2382, 2384, 2386, 2388, 2389, 2392, 2393, 2396, 2398, 2400, 2402, 2404, 2407, 2410, 2411, 2414,
    2417, 2419, 2421, 2423, 2424, 2427, 2428, 2431, 2433, 2435, 2437, 2439, 2442, 2445, 2446, 2449,
    2452, 2454, 2456, 2458, 2459, 2462, 2463, 2466, 2468, 2470, 2472, 2474, 2477, 2480, 2481, 2484,
    2488, 2490, 2492, 2494, 2495, 2498, 2499, 2502, 2504, 2506, 2508, 2510, 2513, 2516, 2517, 2520,
    2524, 2526, 2528, 2530, 2531, 2534, 2535, 2538, 2540, 2542, 2544, 2546, 2549, 2552, 2553, 2556,
    2561, 2563, 2565, 2567, 2568, 2571, 2572, 2575, 2577, 2579, 2581, 2583, 2586, 2589, 2590, 2593,
};
// clang-format on

// The 5-bit key code that DT1 and key scaling go by: the octave and the
// note's group of four. The fourth code of a group plays the next group's
// first note, and detunes and scales as it does.
int keyScaleCode(int keyCode)
{
    auto code = (keyCode >> 2) & 31;
    return (keyCode & 3) == 3 ? std::min(code + 1, 31) : code;
}

int clampAttenuation(int value)
{
    return std::clamp(value, 0, maxAttenuation);
}

// The output accumulators are 18 bits and wrap: past +-131072 a very loud
// sum flips sign before the DAC clamps it to 16 bits.
int wrapAccumulator(int value)
{
    value &= 0x3FFFF;
    return value >= 0x20000 ? value - 0x40000 : value;
}
} // namespace

const std::array<std::uint16_t, 256>& YM2151::getLogSinTable()
{
    static const auto table = []
    {
        auto values = std::array<std::uint16_t, 256> {};

        for (auto i = 0; i < 256; ++i)
        {
            auto angle = (i + 0.5) / 256.0 * std::numbers::pi / 2.0;
            values[i] =
                static_cast<std::uint16_t>(std::lround(-std::log2(std::sin(angle)) * 256.0));
        }

        return values;
    }();

    return table;
}

const std::array<std::uint16_t, 256>& YM2151::getExpTable()
{
    static const auto table = []
    {
        auto values = std::array<std::uint16_t, 256> {};

        for (auto i = 0; i < 256; ++i)
            values[i] = static_cast<std::uint16_t>(
                std::lround((std::exp2(i / 256.0) - 1.0) * 1024.0));

        return values;
    }();

    return table;
}

std::uint32_t YM2151::basePhaseIncrement(int keyCode, int keyFraction)
{
    auto octave = (keyCode >> 4) & 7;
    auto note = keyCode & 15;

    // Notes come in groups of four codes for three semitones; the fourth
    // code of each group plays the next group's first note.
    auto position = (note - (note >> 2)) * 64 + keyFraction;
    position += octave * stepsPerOctave;
    position = std::clamp(position, 0, 8 * stepsPerOctave - 1);

    auto number = static_cast<std::uint32_t>(frequencyNumbers[position % stepsPerOctave]);
    return (number << (position / stepsPerOctave)) >> 2;
}

std::uint32_t YM2151::phaseIncrement(int keyCode,
                                     int keyFraction,
                                     int detune1,
                                     int multiple)
{
    auto increment = static_cast<int>(basePhaseIncrement(keyCode, keyFraction));

    auto code = keyScaleCode(keyCode);
    auto amount = static_cast<int>(detune1Table[detune1 & 3][code]);
    increment += (detune1 & 4) != 0 ? -amount : amount;
    increment &= 0x1FFFF;

    auto scaled = multiple == 0 ? increment >> 1 : increment * multiple;
    return static_cast<std::uint32_t>(scaled) & phaseMask;
}

int YM2151::envelopeIncrement(int rate, std::uint32_t counter) noexcept
{
    if (rate < 2)
        return 0;

    if (rate < 48)
    {
        auto shift = 11 - (rate >> 2);

        if ((counter & ((1u << shift) - 1)) != 0)
            return 0;

        return slowIncrements[rate & 3][(counter >> shift) & 7];
    }

    auto base = 1 << std::min((rate >> 2) - 12, 3);

    if (rate >= 60)
        return 8;

    return base * fastIncrements[rate & 3][counter & 7];
}

int YM2151::operatorOutput(int phase, int attenuation) noexcept
{
    auto index = phase & 0xFF;

    if ((phase & 0x100) != 0)
        index ^= 0xFF;

    auto level = getLogSinTable()[index] + (attenuation << 2);
    auto shift = level >> 8;

    if (shift >= 13)
        return 0;

    auto value = ((getExpTable()[(level & 0xFF) ^ 0xFF] | 0x400) << 2) >> shift;
    return (phase & 0x200) != 0 ? -value : value;
}

int YM2151::dacOutput(int value) noexcept
{
    value = std::clamp(value, -32768, 32767);
    auto shift = 0;

    // The smallest exponent that fits the value in a 10-bit signed mantissa.
    while (shift < 6 && ((value >> shift) > 511 || (value >> shift) < -512))
        ++shift;

    return (value >> shift) * (1 << shift);
}

YM2151::YM2151(std::string_view name, Scheduler& scheduler, Clock clockToUse, int sampleRate)
    : SoundDevice(name, scheduler, sampleRate)
    , machineScheduler(scheduler)
    , clock(clockToUse)
    , sampleClock(Clock::fromHz(clockToUse.hz, clockToUse.divider * clockDivider))
    , averager(sampleClock, sampleRate)
    , timerA(scheduler, std::string(name) + ".timerA", [this] { onTimerA(); })
    , timerB(scheduler, std::string(name) + ".timerB", [this] { onTimerB(); })
{
    reset();
}

void YM2151::reset()
{
    auto hadIrq = irq;
    auto hadPins = registers[controlRegister] & 0xC0;

    registers.fill(0);
    addressLatch = 0;
    busyUntil = Time {};
    operators.fill({});
    channels.fill({});
    sampleCount = 0;
    envelopeCounter = 0;
    envelopeDivider = 1;
    lfoPhase = 0;
    lfoRateBlock = 0;
    lfoNoise = 0;
    amDepth = 0;
    pmDepth = 0;
    amValue = 0;
    pmValue = 0;
    pmValueLateSlots = 0;
    lfoHistory.fill({});
    lfoLatched = {};
    noiseShift = 1;
    noiseCounter = 0;
    noiseBit = false;
    csmKeyOn = false;
    timerAPeriod = 0;
    timerBPeriod = 0;
    status = 0;
    irq = false;
    leftCarry = 0;
    rightCarry = 0;
    lastLeft = 0;
    lastRight = 0;
    timerA.stop();
    timerB.stop();
    averager.reset();

    if (hadIrq)
        irqChanged(false);

    if (hadPins != 0)
        controlPinsChanged(false, false);
}

void YM2151::write(int port, std::uint8_t value)
{
    if ((port & 1) == 0)
        writeAddress(value);
    else
        writeData(value);
}

std::uint8_t YM2151::read(int)
{
    return readStatus();
}

void YM2151::writeAddress(std::uint8_t address)
{
    addressLatch = address;
}

void YM2151::writeData(std::uint8_t value)
{
    auto now = machineScheduler.getCurrentTime();
    busyUntil = clock.timeOf(clock.cyclesAt(now) + busyClocks);
    writeRegister(addressLatch, value);
}

std::uint8_t YM2151::readStatus()
{
    auto busy = machineScheduler.getCurrentTime() < busyUntil ? busyFlag : std::uint8_t {0};
    return static_cast<std::uint8_t>(status | busy);
}

void YM2151::writeRegister(int index, std::uint8_t value)
{
    index &= 0xFF;
    update();

    auto previous = registers[index];
    registers[index] = value;

    switch (index)
    {
        case keyOnRegister:
        {
            auto channel = value & 7;
            // Bits 3-6 key M1, C1, M2, C2.
            constexpr std::array<int, 4> bitToOperator {m1, c1, m2, c2};

            for (auto bit = 0; bit < 4; ++bit)
                operators[slotOf(bitToOperator[bit], channel)].keyRegister =
                    (value & (0x08 << bit)) != 0;

            break;
        }

        case timerControlRegister:
            writeTimerControl(value, previous);
            break;

        case controlRegister:
            if (((previous ^ value) & 0xC0) != 0)
                controlPinsChanged(getCT1(), getCT2());

            break;

        case lfoRateRegister:
            lfoRateBlock = sampleCount >> 3;
            break;

        case lfoDepthRegister:
            // One address for both depths: bit 7 picks PMD.
            if ((value & 0x80) != 0)
                pmDepth = value & 0x7F;
            else
                amDepth = value & 0x7F;

            break;

        default:
            break;
    }
}

// Timers ----------------------------------------------------------------------

std::int64_t YM2151::nextSampleIndex() const noexcept
{
    return sampleClock.cyclesAt(machineScheduler.getCurrentTime());
}

void YM2151::writeTimerControl(std::uint8_t value, std::uint8_t previous)
{
    // A timer starts counting from its reload value when its load bit goes
    // from 0 to 1, and stops when the bit is cleared.
    auto wasLoadedA = (previous & loadA) != 0;
    auto wasLoadedB = (previous & loadB) != 0;

    if ((value & resetFlagA) != 0)
        status &= static_cast<std::uint8_t>(~0x01);

    if ((value & resetFlagB) != 0)
        status &= static_cast<std::uint8_t>(~0x02);

    updateIrq();

    if ((value & loadA) == 0)
        timerA.stop();
    else if (!wasLoadedA)
        startTimerA();

    if ((value & loadB) == 0)
        timerB.stop();
    else if (!wasLoadedB)
        startTimerB();
}

void YM2151::startTimerA()
{
    auto na = (registers[timerAHighRegister] << 2) | (registers[timerALowRegister] & 3);
    timerAPeriod = 1024 - na;
    timerA.startAt(sampleClock.timeOf(nextSampleIndex() + timerAPeriod));
}

void YM2151::startTimerB()
{
    // Timer B counts on a free-running divide-by-16 of the sample clock, so
    // its first count comes at the prescaler's next tick.
    timerBPeriod = 256 - registers[timerBRegister];
    auto firstTick = (nextSampleIndex() / 16 + 1) * 16;
    timerB.startAt(sampleClock.timeOf(firstTick + 16 * (timerBPeriod - 1)));
}

void YM2151::onTimerA()
{
    auto fired = sampleClock.cyclesAt(timerA.getFireTime());

    if ((registers[timerControlRegister] & csmMode) != 0)
    {
        update();
        csmKeyOn = true;
    }

    if ((registers[timerControlRegister] & irqEnableA) != 0)
        setFlag(0x01);

    auto na = (registers[timerAHighRegister] << 2) | (registers[timerALowRegister] & 3);
    timerAPeriod = 1024 - na;
    timerA.startAt(sampleClock.timeOf(fired + timerAPeriod));
}

void YM2151::onTimerB()
{
    auto fired = sampleClock.cyclesAt(timerB.getFireTime());

    if ((registers[timerControlRegister] & irqEnableB) != 0)
        setFlag(0x02);

    timerBPeriod = 256 - registers[timerBRegister];
    timerB.startAt(sampleClock.timeOf(fired + 16 * timerBPeriod));
}

void YM2151::setFlag(int bit)
{
    status |= static_cast<std::uint8_t>(bit);
    updateIrq();
}

void YM2151::updateIrq()
{
    auto asserted = (status & 0x03) != 0;

    if (asserted != irq)
    {
        irq = asserted;
        irqChanged(irq);
    }
}

// Sound -----------------------------------------------------------------------

int YM2151::lfoSteps(std::int64_t block, int lfoRate) noexcept
{
    // A count of 8-sample blocks, restarted by every LFRQ write, clocks the
    // LFO every 2^(15 - exponent) blocks, from the block of the write on.
    // Each clock steps it once, or twice when the mantissa's rate multiplier
    // says so: its bits 3-0 add a step on 8, 4, 2 and 1 of every 16 clocks.
    auto shift = 15 - (lfoRate >> 4);
    auto count = block - lfoRateBlock;

    if ((count & ((std::int64_t {1} << shift) - 1)) != 0)
        return 0;

    auto clocks = static_cast<int>((count >> shift) & 15);
    auto mantissa = lfoRate & 15;
    auto extra = ((mantissa & 8) != 0 && (clocks & 1) == 1)
                 || ((mantissa & 4) != 0 && (clocks & 3) == 2)
                 || ((mantissa & 2) != 0 && (clocks & 7) == 4)
                 || ((mantissa & 1) != 0 && clocks == 8);

    return extra ? 2 : 1;
}

void YM2151::stepLfo() noexcept
{
    // The LFO is computed serially, so it moves and the operators see a new
    // value only once every 8 samples.
    auto held = (registers[testRegister] & 0x02) != 0;

    // The hold clears the counter for the triangle and sets it to all ones
    // for the other waveforms, so all of them start at their top.
    if (held)
        lfoPhase = (registers[controlRegister] & 3) == 2 ? 0 : 255;

    if ((sampleCount & 7) == 0)
    {
        auto steps = lfoSteps(sampleCount >> 3, registers[lfoRateRegister]);

        if (!held && steps != 0)
        {
            lfoPhase = (lfoPhase + steps) & 255;
            lfoNoise = static_cast<int>(noiseShift & 0xFF);
        }

        lfoLatched = lfoWaveform();
    }

    // AM applies 2 samples after the latch, PM 7 (6 from pmLateSlot on).
    amValue = lfoHistory[pmDelay - amDelay].am;
    pmValue = lfoHistory[0].pm;
    pmValueLateSlots = lfoHistory[1].pm;

    for (auto i = 0; i + 1 < pmDelay; ++i)
        lfoHistory[i] = lfoHistory[i + 1];

    lfoHistory[pmDelay - 1] = lfoLatched;
}

YM2151::LfoOutput YM2151::lfoWaveform() const noexcept
{
    // PM is sign and a 7-bit magnitude (the square's is a full 128): the
    // sawtooth's and noise's negative half count down from 127, and the
    // triangle's quarters rise and fall between 0 and 127.
    auto am = 0;
    auto pmNegative = false;
    auto pm = 0;
    // The sawtooth and square run one step ahead of the triangle.
    auto ahead = (lfoPhase + 1) & 0xFF;
    auto tri = lfoPhase;

    switch (registers[controlRegister] & 3)
    {
        case 0: // Sawtooth
            am = 255 - ahead;
            pmNegative = ahead >= 128;
            pm = pmNegative ? ~ahead & 127 : ahead;
            break;

        case 1: // Square
            am = ahead < 128 ? 255 : 0;
            pmNegative = ahead >= 128;
            pm = 128;
            break;

        case 2: // Triangle
            am = tri < 128 ? 255 - tri * 2 : tri * 2 - 256;
            pmNegative = tri >= 128;
            pm = (tri & 64) != 0 ? ~(tri * 2) & 127 : (tri * 2) & 127;
            break;

        default: // Noise (not yet the die's sequence)
            am = lfoNoise;
            pmNegative = lfoNoise >= 128;
            pm = pmNegative ? ~lfoNoise & 127 : lfoNoise;
            break;
    }

    auto magnitude = (pm * pmDepth) >> 7;
    return {(am * amDepth) >> 7, pmNegative ? -magnitude : magnitude};
}

void YM2151::stepNoise() noexcept
{
    // The 17-bit noise register shifts every (32 - NFRQ) / 2 samples.
    auto frequency = registers[noiseRegister] & 31;

    for (auto half = 0; half < 2; ++half)
    {
        if (++noiseCounter < 32 - frequency)
            continue;

        noiseCounter = 0;
        auto feedback = (noiseShift ^ (noiseShift >> 3)) & 1u;
        noiseShift = (noiseShift >> 1) | (feedback << 16);
        noiseBit = (noiseShift & 1u) != 0;
    }
}

int YM2151::keyCode(int channel) const noexcept
{
    return keyScaleCode(registers[keyCodeBase + channel] & 0x7F);
}

int YM2151::envelopeRate(int slot) const noexcept
{
    auto channel = slot & 7;
    auto scaling = registers[attackBase + slot] >> 6;
    auto keyScale = keyCode(channel) >> (3 - scaling);
    auto& op = operators[slot];

    auto slotRate = 0;

    switch (op.state)
    {
        case attack:
            slotRate = registers[attackBase + slot] & 31;
            break;
        case decay:
            slotRate = registers[decay1Base + slot] & 31;
            break;
        case sustain:
            slotRate = registers[decay2Base + slot] & 31;
            break;
        default:
            slotRate = (registers[releaseBase + slot] & 15) * 2 + 1;
            break;
    }

    if (slotRate == 0)
        return 0;

    return std::min(slotRate * 2 + keyScale, 63);
}

void YM2151::updateGates() noexcept
{
    for (auto slot = 0; slot < numOperators; ++slot)
    {
        auto& op = operators[slot];
        auto gate = op.keyRegister || csmKeyOn;

        if (gate == op.gate)
        {
            op.keyAge = static_cast<std::uint8_t>(std::min(op.keyAge + 1, keyDelay));
            continue;
        }

        op.gate = gate;
        op.keyAge = 0;

        if (gate)
        {
            op.state = attack;
            op.phase = 0;

            // The fastest attack rates jump straight to full volume and on
            // into the first decay.
            if (envelopeRate(slot) >= 62)
            {
                op.level = 0;
                op.state = decay;
            }
        }
        else
        {
            op.state = release;
        }
    }

    csmKeyOn = false;
}

void YM2151::stepEnvelope(int slot) noexcept
{
    auto& op = operators[slot];

    // A key change reaches the envelope generator a sample later: a tick in
    // the same sample leaves the operator alone.
    if (op.keyAge < keyDelay)
        return;

    auto slotRate = envelopeRate(slot);
    auto increment = envelopeIncrement(slotRate, envelopeCounter);

    if (op.state == attack)
    {
        if (slotRate >= 62)
            op.level = 0;
        else if (increment > 0)
            op.level += (~op.level * increment) >> 4;

        if (op.level <= 0)
        {
            op.level = 0;
            op.state = decay;
        }

        return;
    }

    op.level = std::min(op.level + increment, maxAttenuation);

    if (op.state == decay)
    {
        auto d1l = registers[releaseBase + slot] >> 4;
        auto sustainLevel = d1l == 15 ? 31 << 5 : d1l << 5;

        if (op.level >= sustainLevel)
            op.state = sustain;
    }
}

void YM2151::stepEnvelopes() noexcept
{
    if (++envelopeDivider < envelopeSamples)
        return;

    envelopeDivider = 0;

    for (auto slot = 0; slot < numOperators; ++slot)
        stepEnvelope(slot);

    ++envelopeCounter;
}

int YM2151::attenuation(int slot) const noexcept
{
    auto& op = operators[slot];
    auto value = op.level + ((registers[totalLevelBase + slot] & 0x7F) << 3);

    if ((registers[decay1Base + slot] & 0x80) != 0)
    {
        auto sensitivity = registers[sensitivityBase + (slot & 7)] & 3;

        if (sensitivity != 0)
            value += (amValue << (sensitivity - 1));
    }

    return clampAttenuation(value);
}

int YM2151::computeOperator(int slot, int modulation) noexcept
{
    auto& op = operators[slot];
    auto channel = slot & 7;

    auto output = 0;
    auto isNoise = slot == numOperators - 1 && (registers[noiseRegister] & 0x80) != 0;

    if (isNoise)
    {
        // The noise level is linear in the attenuation, not exponential: 2040
        // at full volume, down 2 per step, through 0 at 1020 to -6 at 1023.
        auto amplitude = (1020 - attenuation(slot)) * 2;
        output = noiseBit ? amplitude : ~amplitude;
    }
    else
    {
        output = operatorOutput(static_cast<int>(op.phase >> 10) + modulation,
                                attenuation(slot));
    }

    // Advance the phase for the next sample, with this sample's pitch.
    auto pms = (registers[sensitivityBase + channel] >> 4) & 7;
    auto pm = 0;

    if (pms != 0)
    {
        constexpr std::array<int, 8> pmShift {0, 5, 4, 3, 2, 1, -1, -2};
        auto shift = pmShift[pms];
        // Sign and magnitude: a negative depth rounds toward zero, as a
        // positive one does.
        auto value = slot >= pmLateSlot ? pmValueLateSlots : pmValue;
        auto magnitude = std::abs(value);
        pm = shift > 0 ? magnitude >> shift : magnitude * (1 << -shift);
        pm = value < 0 ? -pm : pm;
    }

    auto dt = registers[detuneMultipleBase + slot];
    auto dt2 = registers[decay2Base + slot] >> 6;
    auto fraction = (registers[keyFractionBase + channel] >> 2) + pm + detune2Steps[dt2];
    auto increment = phaseIncrement(
        registers[keyCodeBase + channel] & 0x7F, fraction, (dt >> 4) & 7, dt & 15);
    op.phase = (op.phase + increment) & phaseMask;

    op.output = output;
    return output;
}

YM2151::ChannelOutput YM2151::computeChannel(int channel) noexcept
{
    auto connection = registers[connectionBase + channel] & 7;
    auto feedbackLevel = (registers[connectionBase + channel] >> 3) & 7;
    auto& state = channels[channel];

    auto out = [&](int op) { return operators[slotOf(op, channel)].output; };
    auto run = [&](int op, int modulation)
    { return computeOperator(slotOf(op, channel), modulation); };
    auto mod = [](int value) { return value >> 1; };

    auto feedback = 0;

    if (feedbackLevel != 0)
        feedback = (state.feedback[0] + state.feedback[1]) >> (10 - feedbackLevel);

    auto first = run(m1, feedback);
    state.feedback[1] = state.feedback[0];
    state.feedback[0] = first;

    // Slots run M1, M2, C1, C2: M2 sees C1 from the sample before.
    switch (connection)
    {
        case 0:
            run(m2, mod(out(c1)));
            run(c1, mod(first));
            return {0, run(c2, mod(out(m2)))};
        case 1:
            run(m2, mod(state.feedback[1] + out(c1)));
            run(c1, 0);
            return {0, run(c2, mod(out(m2)))};
        case 2:
            run(m2, mod(out(c1)));
            run(c1, 0);
            return {0, run(c2, mod(first + out(m2)))};
        case 3:
        {
            auto previous = out(c1);
            run(m2, 0);
            run(c1, mod(first));
            return {0, run(c2, mod(previous + out(m2)))};
        }
        case 4:
        {
            auto second = run(m2, 0);
            auto carrier = run(c1, mod(first));
            return {0, carrier + run(c2, mod(second))};
        }
        case 5:
        {
            auto second = run(m2, mod(state.feedback[1]));
            auto carrier = run(c1, mod(first));
            return {second, carrier + run(c2, mod(first))};
        }
        case 6:
        {
            auto second = run(m2, 0);
            auto carrier = run(c1, mod(first));
            return {second, carrier + run(c2, 0)};
        }
        default:
        {
            auto second = run(m2, 0);
            auto carrier = run(c1, 0);
            return {first + second, carrier + run(c2, 0)};
        }
    }
}

int YM2151::step()
{
    updateGates();
    stepLfo();
    stepNoise();
    stepEnvelopes();

    // Each accumulator sums 32 slots in a row, latched at a different point
    // of the slot order: the left one after slot 14 (channel 6's M2), so
    // channel 7's M2 and the C1/C2 carriers come from the sample before;
    // the right one after slot 30, so channel 7's C2 comes from the sample
    // before.
    auto left = leftCarry;
    auto right = rightCarry;
    leftCarry = 0;
    rightCarry = 0;

    for (auto channel = 0; channel < numChannels; ++channel)
    {
        auto value = computeChannel(channel);
        auto routing = registers[connectionBase + channel];
        auto last = channel == numChannels - 1;
        auto lateM2 = last && (routing & 7) >= 5 ? operators[slotOf(m2, channel)].output : 0;
        auto lateC2 = last ? operators[slotOf(c2, channel)].output : 0;

        if ((routing & 0x40) != 0)
        {
            left += value.modulatorSlots - lateM2;
            leftCarry += value.carrierSlots + lateM2;
        }

        if ((routing & 0x80) != 0)
        {
            right += value.modulatorSlots + value.carrierSlots - lateC2;
            rightCarry += lateC2;
        }
    }

    lastLeft = dacOutput(wrapAccumulator(left));
    lastRight = dacOutput(wrapAccumulator(right));
    ++sampleCount;

    return (lastLeft + lastRight) >> 1;
}

void YM2151::render(eacp::Span<std::int16_t> output)
{
    averager.render(output, [this] { return step(); });
}

void YM2151::Operator::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, phase, level, state, keyRegister, gate, keyAge, output)
}

void YM2151::Channel::reflect(Miro::Reflector& ref)
{
    MIRO_FIELDS(ref, feedback)
}

void YM2151::reflect(Miro::Reflector& ref)
{
    SoundDevice::reflect(ref);
    MIRO_FIELDS(ref,
                registers,
                addressLatch,
                busyUntil,
                operators,
                channels,
                sampleCount,
                envelopeCounter,
                envelopeDivider,
                lfoPhase,
                lfoRateBlock,
                lfoNoise,
                amDepth,
                pmDepth,
                amValue,
                pmValue,
                pmValueLateSlots,
                lfoHistory,
                lfoLatched,
                noiseShift,
                noiseCounter,
                noiseBit,
                csmKeyOn,
                timerAPeriod,
                timerBPeriod,
                status,
                irq,
                leftCarry,
                rightCarry,
                lastLeft,
                lastRight)
    ref["averager"](averager);
}

} // namespace Emulate
