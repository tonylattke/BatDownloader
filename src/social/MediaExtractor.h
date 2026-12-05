#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

#include <functional>

// Un elemento descargable de un post/tweet/reel/vídeo
struct MediaItem {
    enum Kind { Image, Video, Audio };
    enum Source { GalleryDl, YtDlp };
    Kind kind = Image;
    Source source = GalleryDl;
    QString directUrl;     // gallery-dl: URL directa del CDN (la baja el motor propio)
    QString pageUrl;       // yt-dlp: URL que se le vuelve a pasar a yt-dlp
    int playlistIndex = 0; // yt-dlp: elemento dentro de un tweet/post con varios vídeos
    QString title;
    QString uploader;
    QString fileName;
    QString thumbnail;
    qint64 size = -1;
    int width = 0;
    int height = 0;
    double duration = 0;
    QList<int> heights;    // calidades de vídeo disponibles
};

// Extrae la lista de medios de una URL con gallery-dl y/o yt-dlp, usando las
// cookies del navegador integrado (Instagram suele exigir sesión iniciada).
class MediaExtractor : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    using Done = std::function<void(const QList<MediaItem> &items, const QString &error)>;

    void extract(const QString &url, Done done);

    static bool isSocialHost(const QString &host);
    static QStringList cookieDomains(const QString &host);
    // ¿Hay sesión iniciada en ese sitio en el navegador integrado? (Instagram: sessionid, X: auth_token)
    static bool hasSession(const QString &host);
    // Argumentos de cookies para yt-dlp/gallery-dl: sesión del navegador integrado o,
    // si no la hay, --cookies-from-browser con el navegador elegido en Opciones
    static QStringList cookieArgs(const QString &url);
    // Nombre para --cookies-from-browser según Opciones › Redes sociales ("" = ninguno)
    static QString externalCookieBrowser();
    static bool looksLikeLoginError(const QString &error);
    static bool requiresLogin(const QUrl &url);
    // Vídeo, reel o directo de Facebook (mejor con yt-dlp que con gallery-dl)
    static bool isFacebookVideo(const QUrl &url);

private:
    void runGalleryDl(const QString &url, std::function<void(QList<MediaItem>, QString)> done);
    void runYtDlp(const QString &url, std::function<void(QList<MediaItem>, QString)> done);
    void runTool(const QString &program, const QStringList &args, std::function<void(int, QByteArray, QString)> done);
};
