#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// Estado de un enlace en la lista de descargas
enum class LinkState {
    Idle,          // esperando a que empiecen las descargas
    Queued,        // listo para empezar en cuanto haya hueco
    Resolving,     // el plugin está obteniendo la URL directa
    WaitingUser,   // necesita al usuario (captcha en el navegador integrado)
    Waiting,       // espera del hoster o reintento programado
    Downloading,
    Paused,        // detenido con lo descargado guardado (se puede reanudar)
    Finished,
    Skipped,       // el archivo ya existía
    Failed,
    Offline,
    Extracting,
    Extracted,
    ExtractFailed,
};

// Disponibilidad en el Capturador de Enlaces
enum class Availability {
    Unknown,
    Checking,
    Online,
    Offline,
    NeedsBrowser, // hoster gratis: se resuelve en el navegador integrado
};

QString linkStateName(LinkState s);
QString availabilityText(Availability a);

struct FilePackage;

struct DownloadLink {
    QString id;
    QString url;
    QStringList mirrors;     // URLs alternativas del mismo archivo (se prueban si falla la principal)
    QString pluginId;        // plugin forzado ("" = el que reconozca la URL)
    QString name;
    qint64 size = -1;
    qint64 done = 0;
    QString host;
    LinkState state = LinkState::Idle;
    Availability availability = Availability::Unknown;
    QString status;          // texto de la columna Estado
    QString comment;
    QString filePath;        // ruta final del archivo descargado
    QVariantMap extra;       // datos del plugin: cabeceras, formato de yt-dlp...
    bool enabled = true;
    int retries = 0;

    // Datos en vivo (no se guardan)
    double speed = 0;
    int connections = 0;
    qint64 eta = -1;

    FilePackage *package = nullptr;

    QJsonObject toJson() const;
    static DownloadLink *fromJson(const QJsonObject &o);
};

struct FilePackage {
    QString id;
    QString name;
    QString folder;     // carpeta donde se guardan sus archivos
    QString password;   // contraseña de extracción conocida
    QString comment;
    QString status;     // estado de la extracción/CRC del paquete
    bool extract = true;
    bool expanded = false;
    bool finishedNotified = false;
    QList<DownloadLink *> links;

    ~FilePackage();
    qint64 totalSize() const;   // -1 si algún tamaño es desconocido
    qint64 totalDone() const;
    double totalSpeed() const;
    int activeConnections() const;
    bool isFinished() const;    // todos los enlaces activados terminados u omitidos

    QJsonObject toJson() const;
    static FilePackage *fromJson(const QJsonObject &o);
};

QString newId();
