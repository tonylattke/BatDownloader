#include "SpeedLimiter.h"

namespace {
qint64 g_limit = 0;
double g_tokens = 0;
QElapsedTimer g_clock;
} // namespace

void SpeedLimiter::setLimit(qint64 bytesPerSecond)
{
    g_limit = qMax<qint64>(0, bytesPerSecond);
    g_tokens = 0;
    g_clock.restart();
}

bool SpeedLimiter::active()
{
    return g_limit > 0;
}

void SpeedLimiter::refill()
{
    if (!g_clock.isValid())
        g_clock.start();
    const qint64 ms = g_clock.restart();
    g_tokens += double(g_limit) * double(ms) / 1000.0;
    // Como mucho medio segundo acumulado, para no dar picos
    g_tokens = qMin(g_tokens, double(g_limit) / 2.0 + 1.0);
}

qint64 SpeedLimiter::take(qint64 wanted)
{
    if (g_limit <= 0 || wanted <= 0)
        return wanted;
    refill();
    const qint64 allowed = qMin(wanted, qint64(g_tokens));
    g_tokens -= double(allowed);
    return allowed;
}
