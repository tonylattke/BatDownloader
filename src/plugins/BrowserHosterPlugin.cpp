#include "BrowserHosterPlugin.h"

#include "app/Settings.h"
#include "browser/BrowserService.h"
#include "core/LinkUtils.h"
#include "core/Net.h"
#include "plugins/MediafirePlugin.h"

#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QWebEngineDownloadRequest>

BrowserHosterPlugin::BrowserHosterPlugin(QObject *parent)
    : Plugin(parent)
{
    connect(BrowserService::instance(), &BrowserService::requestClosed, this, [this](const QString &requestId) {
        if (ResolveFn done = m_pending.take(requestId))
            done(ResolveResult::failure(tr("Cancelado: se cerró la pestaña del navegador"), false));
    });
}

QStringList BrowserHosterPlugin::knownHosts()
{
    static const QStringList hosts = {
        QStringLiteral("rapidgator.net"),  QStringLiteral("rg.to"),           QStringLiteral("1fichier.com"),
        QStringLiteral("alterupload.com"), QStringLiteral("cjoint.net"),      QStringLiteral("desfichiers.com"),
        QStringLiteral("dfichiers.com"),   QStringLiteral("megadl.fr"),       QStringLiteral("mesfichiers.org"),
        QStringLiteral("piecejointe.net"), QStringLiteral("pjointe.com"),     QStringLiteral("tenvoi.com"),
        QStringLiteral("dl4free.com"),     QStringLiteral("ddownload.com"),   QStringLiteral("ddl.to"),
        QStringLiteral("katfile.com"),     QStringLiteral("katfile.cloud"),   QStringLiteral("nitroflare.com"),
        QStringLiteral("nitro.download"),  QStringLiteral("turbobit.net"),    QStringLiteral("hitfile.net"),
        QStringLiteral("uploadgig.com"),   QStringLiteral("mega.nz"),         QStringLiteral("mega.co.nz"),
        QStringLiteral("filefactory.com"), QStringLiteral("uploady.io"),      QStringLiteral("fikper.com"),
        QStringLiteral("send.cm"),         QStringLiteral("krakenfiles.com"), QStringLiteral("workupload.com"),
        QStringLiteral("usersdrive.com"),  QStringLiteral("hexload.com"),     QStringLiteral("drop.download"),
        QStringLiteral("dropapk.to"),      QStringLiteral("uptobox.com"),     QStringLiteral("filestore.me"),
        QStringLiteral("clicknupload.click"), QStringLiteral("clicknupload.org"), QStringLiteral("dailyuploads.net"),
        QStringLiteral("file-upload.org"), QStringLiteral("filespayout.com"), QStringLiteral("frdl.io"),
        QStringLiteral("hexupload.net"),   QStringLiteral("mixdrop.co"),      QStringLiteral("rapidcloud.cc"),
        QStringLiteral("upload.ee"),       QStringLiteral("uploadhaven.com"), QStringLiteral("userupload.net"),
        QStringLiteral("vikingfile.com"),  QStringLiteral("buzzheavier.com"), QStringLiteral("qiwi.gg"),
        QStringLiteral("filer.net"),       QStringLiteral("drive.google.com"), QStringLiteral("dropbox.com"),
        QStringLiteral("terabox.com"),     QStringLiteral("4shared.com"),     QStringLiteral("zippyshare.day"),
    };
    return hosts;
}

bool BrowserHosterPlugin::canHandle(const QUrl &url) const
{
    const QString host = LinkUtils::hostOf(url);
    for (const QString &h : knownHosts())
        if (host == h || host.endsWith(QLatin1Char('.') + h))
            return true;
    return false;
}

void BrowserHosterPlugin::check(const LinkRequest &request, CheckFn done)
{
    // Sin captcha no se puede saber gran cosa: se mira la página por si el archivo ya no existe
    const QUrl url = request.url;
    const QString name = request.name;
    if (LinkUtils::hostOf(url).startsWith(QStringLiteral("mega."))) {
        CheckResult r;
        r.availability = Availability::NeedsBrowser;
        r.name = name.isEmpty() ? tr("Archivo de Mega") : name;
        done(r);
        return;
    }
    Net::get(url, this, [done, url, name](const Net::Response &r) {
        CheckResult result;
        result.name = name.isEmpty() ? LinkUtils::fileNameFromUrl(url) : name;
        const QString html = r.text();
        static const QRegularExpression gone(
            QStringLiteral(R"(file (?:was |has been )?(?:not found|deleted|removed)|no longer available|does not exist|file is gone|archivo no existe|fichier (?:n'existe|introuvable)|File Not Found)"),
            QRegularExpression::CaseInsensitiveOption);
        if (r.status == 404 || r.status == 410 || (r.ok() && gone.match(html).hasMatch() && html.size() < 400000)) {
            result.availability = Availability::Offline;
            done(result);
            return;
        }
        result.availability = Availability::NeedsBrowser;
        if (r.ok()) {
            // Tamaño mostrado en la página ("Size: 1.25 GB", "(350 MB)")
            static const QRegularExpression size(QStringLiteral(R"((\d+(?:[.,]\d+)?)\s*(KB|MB|GB|TB|KiB|MiB|GiB|TiB)\b)"),
                                                 QRegularExpression::CaseInsensitiveOption);
            const auto m = size.match(html);
            if (m.hasMatch())
                result.size = MediafirePlugin::parseSize(m.captured(0));
            static const QRegularExpression title(QStringLiteral(R"(<title>\s*(?:Download(?:ing)?\s+(?:file\s+)?)?([^<|]+?\.[A-Za-z0-9]{2,5})\b)"),
                                                  QRegularExpression::CaseInsensitiveOption);
            const auto t = title.match(html);
            if (t.hasMatch() && name.isEmpty())
                result.name = LinkUtils::sanitizeFileName(QTextDocumentFragment::fromHtml(t.captured(1)).toPlainText());
        }
        done(result);
    });
}

void BrowserHosterPlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    const QString requestId = request.id;
    m_pending.insert(requestId, done);
    const QString banner =
        tr("BatDownloader necesita tu ayuda para «%1»: pulsa el botón de descarga gratis, resuelve el captcha y espera. "
           "La descarga se capturará automáticamente y seguirá en la lista de Descargas.")
            .arg(request.name.isEmpty() ? request.url.toString() : request.name);
    status(LinkState::WaitingUser, tr("Esperando al usuario en la pestaña Navegador"));
    const bool browserOnly = request.extra.value(QStringLiteral("browserOnly")).toBool();
    const QString folder = request.folder;
    const QString name = request.name;
    BrowserService::instance()->captureDownload(
        requestId, request.url, banner, [this, requestId, browserOnly, folder, name](QWebEngineDownloadRequest *download) {
            ResolveFn finish = m_pending.take(requestId);
            if (!finish) {
                download->cancel();
                return;
            }
            const QString scheme = download->url().scheme().toLower();
            const bool http = scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
            QString fileName = LinkUtils::sanitizeFileName(download->downloadFileName());
            if (fileName.isEmpty())
                fileName = name;
            if (http && !browserOnly && Settings::instance()->browserHandOff()) {
                QVariantMap headers;
                if (download->page())
                    headers.insert(QStringLiteral("Referer"), download->page()->url().toString());
                ResolveResult r = ResolveResult::http(download->url(), fileName, headers);
                r.rejectHtml = true;
                download->cancel();
                finish(r);
                return;
            }
            download->setDownloadDirectory(folder);
            download->setDownloadFileName(fileName);
            download->accept();
            ResolveResult r;
            r.kind = ResolveResult::Browser;
            r.browserDownload = download;
            r.fileName = fileName;
            finish(r);
        });
}

void BrowserHosterPlugin::cancel(const QString &requestId)
{
    m_pending.remove(requestId);
    BrowserService::instance()->cancelCapture(requestId);
}
