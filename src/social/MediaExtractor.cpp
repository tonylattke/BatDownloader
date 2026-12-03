#include "MediaExtractor.h"

#include "app/Settings.h"
#include "browser/BrowserService.h"
#include "core/LinkUtils.h"
#include "extract/ToolManager.h"

#include <QJsonArray>
#include <QNetworkCookie>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <functional>

namespace {
QString str(const QJsonObject &o, const char *key)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isString())
        return v.toString();
    if (v.isDouble())
        return QString::number(qint64(v.toDouble()));
    return {};
}

bool isVideoExtension(const QString &ext)
{
    static const QSet<QString> video = {QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("mov"),
                                        QStringLiteral("m4v"), QStringLiteral("mkv"), QStringLiteral("m3u8")};
    return video.contains(ext.toLower());
}

QString shortText(QString text)
{
    text = text.simplified();
    if (text.size() > 90)
        text = text.left(87) + QStringLiteral("...");
    return text;
}

QString uploaderOf(const QJsonObject &kw)
{
    for (const char *key : {"username", "owner_username", "uploader"}) {
        const QString v = str(kw, key);
        if (!v.isEmpty())
            return v;
    }
    for (const char *key : {"author", "user", "owner"}) {
        const QJsonObject o = kw.value(QLatin1String(key)).toObject();
        const QString v = str(o, "name").isEmpty() ? str(o, "username") : str(o, "name");
        if (!v.isEmpty())
            return v;
    }
    return {};
}

// Salida de "gallery-dl -j": [[2, {directorio}], [3, "url", {archivo}], [6, "url", {...}] ...]
QList<MediaItem> parseGalleryDl(const QByteArray &json)
{
    QList<MediaItem> items;
    const QJsonArray root = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &v : root) {
        const QJsonArray msg = v.toArray();
        if (msg.size() < 3 || msg.at(0).toInt() != 3)
            continue;
        QString url = msg.at(1).toString();
        const QJsonObject kw = msg.at(2).toObject();
        MediaItem item;
        const QString ext = str(kw, "extension");
        item.uploader = uploaderOf(kw);
        QString title = str(kw, "description");
        if (title.isEmpty())
            title = str(kw, "content");
        if (title.isEmpty())
            title = str(kw, "title");
        item.title = shortText(title);
        item.width = kw.value(QStringLiteral("width")).toInt();
        item.height = kw.value(QStringLiteral("height")).toInt();
        if (url.startsWith(QStringLiteral("ytdl:"))) {
            // gallery-dl delega este vídeo en yt-dlp (streaming)
            item.source = MediaItem::YtDlp;
            item.kind = MediaItem::Video;
            item.pageUrl = url.mid(5);
        } else {
            item.source = MediaItem::GalleryDl;
            item.directUrl = url;
            item.kind = isVideoExtension(ext) ? MediaItem::Video : MediaItem::Image;
        }
        const QString base = str(kw, "filename");
        QString name = base.isEmpty() ? LinkUtils::fileNameFromUrl(QUrl(url)) : base + QLatin1Char('.') + (ext.isEmpty() ? QStringLiteral("jpg") : ext);
        if (!item.uploader.isEmpty())
            name = item.uploader + QStringLiteral(" - ") + name;
        item.fileName = LinkUtils::sanitizeFileName(name);
        if (item.kind == MediaItem::Image)
            item.thumbnail = item.directUrl;
        for (const char *key : {"display_url", "thumbnail", "thumbnail_url", "preview"}) {
            if (!item.thumbnail.isEmpty())
                break;
            item.thumbnail = str(kw, key);
        }
        items << item;
    }
    return items;
}

MediaItem itemFromYtDlp(const QJsonObject &o, const QString &inputUrl, int index)
{
    MediaItem item;
    item.source = MediaItem::YtDlp;
    const QString vcodec = str(o, "vcodec");
    item.kind = vcodec == QStringLiteral("none") ? MediaItem::Audio : MediaItem::Video;
    item.title = shortText(str(o, "title"));
    item.uploader = str(o, "uploader");
    if (item.uploader.isEmpty())
        item.uploader = str(o, "channel");
    item.pageUrl = str(o, "webpage_url");
    if (item.pageUrl.isEmpty())
        item.pageUrl = str(o, "original_url");
    if (item.pageUrl.isEmpty())
        item.pageUrl = inputUrl;
    item.playlistIndex = index;
    item.thumbnail = str(o, "thumbnail");
    item.size = qint64(o.value(QStringLiteral("filesize")).toDouble(-1));
    if (item.size <= 0)
        item.size = qint64(o.value(QStringLiteral("filesize_approx")).toDouble(-1));
    item.width = o.value(QStringLiteral("width")).toInt();
    item.height = o.value(QStringLiteral("height")).toInt();
    item.duration = o.value(QStringLiteral("duration")).toDouble();
    QSet<int> heights;
    for (const QJsonValue &f : o.value(QStringLiteral("formats")).toArray()) {
        const int h = f.toObject().value(QStringLiteral("height")).toInt();
        if (h > 0)
            heights.insert(h);
    }
    item.heights = QList<int>(heights.begin(), heights.end());
    std::sort(item.heights.begin(), item.heights.end(), std::greater<int>());
    QString ext = str(o, "ext");
    if (ext.isEmpty())
        ext = QStringLiteral("mp4");
    QString name = item.title.isEmpty() ? str(o, "id") : item.title;
    if (!item.uploader.isEmpty())
        name = item.uploader + QStringLiteral(" - ") + name;
    item.fileName = LinkUtils::sanitizeFileName(name + QLatin1Char('.') + ext);
    return item;
}

QList<MediaItem> parseYtDlp(const QByteArray &json, const QString &inputUrl)
{
    QList<MediaItem> items;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.isEmpty())
        return items;
    const QJsonArray entries = root.value(QStringLiteral("entries")).toArray();
    if (root.value(QStringLiteral("_type")).toString() == QStringLiteral("playlist") || !entries.isEmpty()) {
        int index = 0;
        for (const QJsonValue &e : entries) {
            ++index;
            const QJsonObject o = e.toObject();
            if (o.isEmpty())
                continue;
            MediaItem item = itemFromYtDlp(o, inputUrl, index);
            // En un tweet con varios vídeos todos comparten la URL: se elige por índice
            if (item.pageUrl == inputUrl || item.pageUrl.isEmpty()) {
                item.pageUrl = inputUrl;
            } else {
                item.playlistIndex = 0;
            }
            items << item;
        }
        return items;
    }
    items << itemFromYtDlp(root, inputUrl, 0);
    return items;
}

QString lastError(const QString &output)
{
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it)
        if (it->contains(QStringLiteral("ERROR")) || it->contains(QStringLiteral("[error]")))
            return it->trimmed();
    return lines.isEmpty() ? QString() : lines.last().trimmed();
}
} // namespace

bool MediaExtractor::isSocialHost(const QString &host)
{
    return host == QStringLiteral("twitter.com") || host == QStringLiteral("x.com") || host == QStringLiteral("mobile.twitter.com")
           || host == QStringLiteral("mobile.x.com") || host == QStringLiteral("instagram.com")
           || host.endsWith(QStringLiteral(".instagram.com"));
}

QStringList MediaExtractor::cookieDomains(const QString &host)
{
    if (host.contains(QStringLiteral("instagram")))
        return {QStringLiteral("instagram.com")};
    if (host.contains(QStringLiteral("twitter")) || host == QStringLiteral("x.com") || host.endsWith(QStringLiteral(".x.com")))
        return {QStringLiteral("x.com"), QStringLiteral("twitter.com")};
    // Para el resto, solo las cookies de ese sitio
    QString base = host;
    const QStringList parts = host.split(QLatin1Char('.'));
    if (parts.size() > 2)
        base = parts.mid(parts.size() - 2).join(QLatin1Char('.'));
    return {base};
}

bool MediaExtractor::hasSession(const QString &host)
{
    CookieJar *jar = BrowserService::instance()->cookieJar();
    if (!jar)
        return false;
    QByteArray sessionCookie;
    if (host.contains(QStringLiteral("instagram")))
        sessionCookie = "sessionid";
    else if (host.contains(QStringLiteral("twitter")) || host == QStringLiteral("x.com") || host.endsWith(QStringLiteral(".x.com")))
        sessionCookie = "auth_token";
    else
        return !ToolManager::instance()->exportCookies(cookieDomains(host)).isEmpty();
    const QStringList domains = cookieDomains(host);
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const QNetworkCookie &c : jar->cookies()) {
        if (c.name() != sessionCookie || c.value().isEmpty())
            continue;
        if (!c.isSessionCookie() && c.expirationDate().isValid() && c.expirationDate() < now)
            continue;
        QString d = c.domain();
        if (d.startsWith(QLatin1Char('.')))
            d.remove(0, 1);
        for (const QString &want : domains)
            if (d == want || d.endsWith(QLatin1Char('.') + want))
                return true;
    }
    return false;
}

QString MediaExtractor::externalCookieBrowser()
{
    // Mismo orden que el desplegable de Opciones › Redes sociales
    static const QStringList names = {QString(), QStringLiteral("firefox"), QStringLiteral("chrome"), QStringLiteral("edge"),
                                      QStringLiteral("brave"), QStringLiteral("opera"), QStringLiteral("vivaldi"),
                                      QStringLiteral("chromium")};
    const int index = Settings::instance()->socialCookieSource();
    return index > 0 && index < names.size() ? names.at(index) : QString();
}

QStringList MediaExtractor::cookieArgs(const QString &url)
{
    const QString host = LinkUtils::hostOf(QUrl(url));
    const QString file = ToolManager::instance()->exportCookies(cookieDomains(host));
    if (!file.isEmpty() && hasSession(host))
        return {QStringLiteral("--cookies"), file};
    const QString browser = externalCookieBrowser();
    if (!browser.isEmpty())
        return {QStringLiteral("--cookies-from-browser"), browser};
    if (!file.isEmpty())
        return {QStringLiteral("--cookies"), file};
    return {};
}

bool MediaExtractor::requiresLogin(const QUrl &url)
{
    const QString host = LinkUtils::hostOf(url);
    // Las stories y highlights de Instagram solo se ven con sesión iniciada
    return host.contains(QStringLiteral("instagram")) && url.path().startsWith(QStringLiteral("/stories/"));
}

bool MediaExtractor::looksLikeLoginError(const QString &error)
{
    static const QStringList markers = {QStringLiteral("log in"), QStringLiteral("login"), QStringLiteral("logged"),
                                        QStringLiteral("authentication"), QStringLiteral("authenticate"),
                                        QStringLiteral("--cookies"), QStringLiteral("AuthRequired"),
                                        QStringLiteral("AuthorizationError")};
    for (const QString &m : markers)
        if (error.contains(m, Qt::CaseInsensitive))
            return true;
    return false;
}

void MediaExtractor::runTool(const QString &program, const QStringList &args, std::function<void(int, QByteArray, QString)> done)
{
    auto *process = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    process->setProcessEnvironment(env);
    connect(process, &QProcess::finished, this, [process, done](int code, QProcess::ExitStatus status) {
        const QByteArray out = process->readAllStandardOutput();
        const QString err = QString::fromUtf8(process->readAllStandardError());
        process->deleteLater();
        done(status == QProcess::NormalExit ? code : -1, out, err);
    });
    connect(process, &QProcess::errorOccurred, this, [process, done, program](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done(-1, {}, tr("No se pudo ejecutar %1").arg(program));
    });
    process->start(program, args);
    process->closeWriteChannel();
}

void MediaExtractor::runGalleryDl(const QString &url, std::function<void(QList<MediaItem>, QString)> done)
{
    const QString exe = ToolManager::instance()->path(ToolManager::GalleryDl);
    if (exe.isEmpty()) {
        done({}, tr("gallery-dl no está instalado (Opciones › Herramientas externas)"));
        return;
    }
    QStringList args{QStringLiteral("-j")};
    args << cookieArgs(url) << url;
    runTool(exe, args, [done](int code, const QByteArray &out, const QString &err) {
        const QList<MediaItem> items = parseGalleryDl(out);
        if (items.isEmpty())
            done({}, code == 0 ? tr("gallery-dl no encontró nada") : lastError(err));
        else
            done(items, {});
    });
}

void MediaExtractor::runYtDlp(const QString &url, std::function<void(QList<MediaItem>, QString)> done)
{
    const QString exe = ToolManager::instance()->path(ToolManager::YtDlp);
    if (exe.isEmpty()) {
        done({}, tr("yt-dlp no está instalado (Opciones › Herramientas externas)"));
        return;
    }
    QStringList args{QStringLiteral("-J"), QStringLiteral("--no-warnings")};
    const QUrl parsed(url);
    if (parsed.query().contains(QStringLiteral("list=")) || parsed.path().contains(QStringLiteral("/playlist")))
        args << QStringLiteral("--flat-playlist");
    args << cookieArgs(url) << url;
    runTool(exe, args, [done, url](int code, const QByteArray &out, const QString &err) {
        const QList<MediaItem> items = parseYtDlp(out, url);
        if (items.isEmpty())
            done({}, code == 0 ? tr("yt-dlp no encontró nada") : lastError(err));
        else
            done(items, {});
    });
}

void MediaExtractor::extract(const QString &url, Done done)
{
    const QString host = LinkUtils::hostOf(QUrl(url));
    QPointer<MediaExtractor> self(this);
    // Sin sesión, explica qué hacer en vez de mostrar solo el error en inglés de yt-dlp
    const bool loggedIn = hasSession(host) || !externalCookieBrowser().isEmpty();
    done = [done, host, loggedIn, url](const QList<MediaItem> &items, const QString &error) {
        if (!items.isEmpty() || (!looksLikeLoginError(error) && !(requiresLogin(QUrl(url)) && !loggedIn))) {
            done(items, error);
            return;
        }
        QString site = host;
        if (host.contains(QStringLiteral("instagram")))
            site = QStringLiteral("Instagram");
        else if (host.contains(QStringLiteral("twitter")) || host == QStringLiteral("x.com") || host.endsWith(QStringLiteral(".x.com")))
            site = QStringLiteral("X");
        QString help;
        if (!hasSession(host))
            help = tr("%1 exige iniciar sesión para este contenido y no hay sesión iniciada en el navegador integrado. "
                      "Pulsa «Iniciar sesión en %1», entra con tu cuenta y vuelve a pulsar «Analizar». "
                      "También puedes usar las cookies de tu navegador habitual en Opciones › Redes sociales.")
                       .arg(site);
        else
            help = tr("%1 ha rechazado la sesión del navegador integrado (puede haber caducado o la cuenta no tiene acceso). "
                      "Vuelve a iniciar sesión en %1 desde la pestaña Navegador y reinténtalo.")
                       .arg(site);
        done(items, error.isEmpty() ? help : help + QStringLiteral("\n\n") + error);
    };
    if (!isSocialHost(host)) {
        runYtDlp(url, [done](const QList<MediaItem> &items, const QString &error) { done(items, error); });
        return;
    }
    // X/Instagram: gallery-dl encuentra fotos y vídeos; yt-dlp como respaldo (y al revés)
    const bool twitterWithoutLogin = !host.contains(QStringLiteral("instagram")) && !hasSession(host)
                                     && externalCookieBrowser().isEmpty();
    auto first = [this, twitterWithoutLogin](const QString &u, std::function<void(QList<MediaItem>, QString)> cb) {
        if (twitterWithoutLogin)
            runYtDlp(u, cb);
        else
            runGalleryDl(u, cb);
    };
    first(url, [self, url, done, twitterWithoutLogin](const QList<MediaItem> &items, const QString &error) {
        if (!items.isEmpty() || !self) {
            done(items, error);
            return;
        }
        auto fallback = [done, error](const QList<MediaItem> &more, const QString &error2) {
            done(more, more.isEmpty() ? (error.isEmpty() ? error2 : error + QStringLiteral("\n") + error2) : QString());
        };
        if (twitterWithoutLogin)
            self->runGalleryDl(url, fallback);
        else
            self->runYtDlp(url, fallback);
    });
}
