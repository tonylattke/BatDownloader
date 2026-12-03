#pragma once

#include <QElapsedTimer>
#include <QtGlobal>

// Límite de velocidad global (cubo de fichas). Las descargas piden permiso
// para leer N bytes y reciben cuántos pueden leer ahora; el resto se queda en
// el búfer del socket, lo que frena al servidor por TCP.
class SpeedLimiter
{
public:
    static void setLimit(qint64 bytesPerSecond); // 0 = sin límite
    static bool active();
    static qint64 take(qint64 wanted);

private:
    static void refill();
};
