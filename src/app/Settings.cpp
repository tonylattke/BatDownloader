#include "Settings.h"

#include <QDir>
#include <QHash>
#include <QStandardPaths>

namespace {
QString defaultDownloadFolder()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir::cleanPath(base + QStringLiteral("/BatDownloader"));
}

const QHash<QString, QVariant> &defaults()
{
    static const QHash<QString, QVariant> d = {
        {QStringLiteral("general/downloadFolder"), defaultDownloadFolder()},
        {QStringLiteral("general/maxParallel"), 3},
        {QStringLiteral("general/perHostEnabled"), false},
        {QStringLiteral("general/maxPerHost"), 1},
        {QStringLiteral("general/maxChunks"), 4},
        {QStringLiteral("general/removeFinished"), 0},
        {QStringLiteral("general/fileExists"), 0},
        {QStringLiteral("general/autoStart"), 2},
        {QStringLiteral("general/countdown"), true},
        {QStringLiteral("general/countdownSecs"), 10},
        {QStringLiteral("general/groupSingles"), true},
        {QStringLiteral("general/checkCrc"), true},
        {QStringLiteral("general/restartOnCrcFail"), false},
        {QStringLiteral("general/clipboardMonitor"), true},
        {QStringLiteral("general/wasRunning"), false},

        {QStringLiteral("extract/enabled"), true},
        {QStringLiteral("extract/autoExtract"), true},
        {QStringLiteral("extract/toOtherFolder"), false},
        {QStringLiteral("extract/folder"), QDir::toNativeSeparators(defaultDownloadFolder() + QStringLiteral("/<jd:packagename>"))},
        {QStringLiteral("extract/createSubfolder"), false},
        {QStringLiteral("extract/deleteArchives"), 0},
        {QStringLiteral("extract/deleteLinks"), false},
        {QStringLiteral("extract/ifExists"), 0},
        {QStringLiteral("extract/exclude"),
         QStringLiteral("##Una expresión regular por línea; las líneas con ## son comentarios\n"
                        "## Usa / como separador de carpetas\n"
                        "##Ejemplo para no extraer las carpetas sample:\n"
                        "##.*sample/.*\n"
                        "##Ejemplo para no extraer imágenes JPEG:\n"
                        "##.*\\.jpe?g\n")},
        {QStringLiteral("extract/passwords"), QString()},

        {QStringLiteral("connection/speedLimit"), 0},
        {QStringLiteral("connection/proxy"), QString()},
        {QStringLiteral("connection/userAgent"), QString()},
        {QStringLiteral("connection/retries"), 3},
        {QStringLiteral("connection/timeout"), 60},

        {QStringLiteral("browser/handOff"), true},
        {QStringLiteral("browser/clickNLoad"), true},
        // 9666 es el puerto estándar (el que usan las webs); otro solo sirve para pruebas
        {QStringLiteral("browser/clickNLoadPort"), 9666},

        {QStringLiteral("social/quality"), 0},
        {QStringLiteral("social/subfolder"), QStringLiteral("Redes sociales")},
        {QStringLiteral("social/template"), QStringLiteral("%(uploader|Desconocido)s - %(title).80B [%(id)s].%(ext)s")},
        {QStringLiteral("social/cookieSource"), 0},

        {QStringLiteral("ui/closeToTray"), false},
        {QStringLiteral("ui/notifications"), true},
        {QStringLiteral("ui/language"), QStringLiteral("es")},
    };
    return d;
}
} // namespace

Settings *Settings::instance()
{
    static Settings *s = new Settings;
    return s;
}

Settings::Settings()
    : QObject(nullptr)
{
}

QString Settings::downloadFolder() const
{
    const QString folder = value(QStringLiteral("general/downloadFolder")).toString().trimmed();
    return QDir::cleanPath(QDir::fromNativeSeparators(folder.isEmpty() ? defaultDownloadFolder() : folder));
}

QVariant Settings::defaultValue(const QString &key)
{
    return defaults().value(key);
}

QVariant Settings::value(const QString &key) const
{
    return m_settings.value(key, defaults().value(key));
}

void Settings::setValue(const QString &key, const QVariant &value)
{
    if (m_settings.value(key, defaults().value(key)) == value)
        return;
    m_settings.setValue(key, value);
    Q_EMIT changed(key);
}
