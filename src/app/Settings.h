#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariant>

// Opciones de la aplicación (QSettings) con acceso tipado.
// Cada cambio emite changed(clave) para que el resto se adapte al momento.
class Settings : public QObject
{
    Q_OBJECT
public:
    static Settings *instance();

    QVariant value(const QString &key) const;
    void setValue(const QString &key, const QVariant &value);
    static QVariant defaultValue(const QString &key);

    // General
    QString downloadFolder() const;
    int maxParallel() const { return value(QStringLiteral("general/maxParallel")).toInt(); }
    bool perHostLimitEnabled() const { return value(QStringLiteral("general/perHostEnabled")).toBool(); }
    int maxPerHost() const { return value(QStringLiteral("general/maxPerHost")).toInt(); }
    int maxChunks() const { return value(QStringLiteral("general/maxChunks")).toInt(); }
    int removeFinished() const { return value(QStringLiteral("general/removeFinished")).toInt(); } // 0 nunca, 1 al terminar, 2 al terminar el paquete
    int fileExists() const { return value(QStringLiteral("general/fileExists")).toInt(); }         // 0 preguntar, 1 sobrescribir, 2 omitir, 3 renombrar
    int autoStart() const { return value(QStringLiteral("general/autoStart")).toInt(); }           // 0 nunca, 1 siempre, 2 si estaban en marcha
    bool startCountdown() const { return value(QStringLiteral("general/countdown")).toBool(); }
    int countdownSeconds() const { return value(QStringLiteral("general/countdownSecs")).toInt(); }
    bool groupSingles() const { return value(QStringLiteral("general/groupSingles")).toBool(); }
    bool checkCrc() const { return value(QStringLiteral("general/checkCrc")).toBool(); }
    bool restartOnCrcFail() const { return value(QStringLiteral("general/restartOnCrcFail")).toBool(); }
    bool clipboardMonitor() const { return value(QStringLiteral("general/clipboardMonitor")).toBool(); }
    bool wasRunning() const { return value(QStringLiteral("general/wasRunning")).toBool(); }

    // Extractor
    bool extractEnabled() const { return value(QStringLiteral("extract/enabled")).toBool(); }
    bool autoExtract() const { return value(QStringLiteral("extract/autoExtract")).toBool(); }
    bool extractToOtherFolder() const { return value(QStringLiteral("extract/toOtherFolder")).toBool(); }
    QString extractFolder() const { return value(QStringLiteral("extract/folder")).toString(); }
    bool extractSubfolder() const { return value(QStringLiteral("extract/createSubfolder")).toBool(); }
    int deleteArchives() const { return value(QStringLiteral("extract/deleteArchives")).toInt(); } // 0 no, 1 papelera, 2 definitivamente
    bool deleteArchiveLinks() const { return value(QStringLiteral("extract/deleteLinks")).toBool(); }
    int extractIfExists() const { return value(QStringLiteral("extract/ifExists")).toInt(); }      // 0 sobrescribir, 1 omitir, 2 renombrar
    QString extractExclude() const { return value(QStringLiteral("extract/exclude")).toString(); }
    QString passwords() const { return value(QStringLiteral("extract/passwords")).toString(); }

    // Conexión
    int speedLimitKiB() const { return value(QStringLiteral("connection/speedLimit")).toInt(); }   // 0 = sin límite
    QString proxy() const { return value(QStringLiteral("connection/proxy")).toString(); }
    QString userAgent() const { return value(QStringLiteral("connection/userAgent")).toString(); }
    int maxRetries() const { return value(QStringLiteral("connection/retries")).toInt(); }
    int timeoutSeconds() const { return value(QStringLiteral("connection/timeout")).toInt(); }

    // Navegador
    bool browserHandOff() const { return value(QStringLiteral("browser/handOff")).toBool(); }
    bool clickNLoad() const { return value(QStringLiteral("browser/clickNLoad")).toBool(); }
    int clickNLoadPort() const { return value(QStringLiteral("browser/clickNLoadPort")).toInt(); }

    // Redes sociales
    int socialQuality() const { return value(QStringLiteral("social/quality")).toInt(); } // 0 mejor, 1 1080p, 2 720p, 3 480p, 4 solo audio
    QString socialSubfolder() const { return value(QStringLiteral("social/subfolder")).toString(); }
    QString socialTemplate() const { return value(QStringLiteral("social/template")).toString(); }
    // 0 solo el navegador integrado; 1.. cookies de Firefox, Chrome, Edge... si no hay sesión en el integrado
    int socialCookieSource() const { return value(QStringLiteral("social/cookieSource")).toInt(); }

    // Herramientas externas (vacío = buscar automáticamente)
    QString toolPath(const QString &tool) const { return value(QStringLiteral("tools/") + tool).toString(); }

    // Interfaz
    bool closeToTray() const { return value(QStringLiteral("ui/closeToTray")).toBool(); }
    bool notifications() const { return value(QStringLiteral("ui/notifications")).toBool(); }

Q_SIGNALS:
    void changed(const QString &key);

private:
    Settings();
    mutable QSettings m_settings;
};
