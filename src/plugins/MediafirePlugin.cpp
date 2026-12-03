#include "MediafirePlugin.h"

#include "core/LinkUtils.h"
#include "core/Net.h"

#include <QRegularExpression>
#include <QTextDocumentFragment>

bool MediafirePlugin::canHandle(const QUrl &url) const
{
    const QString host = LinkUtils::hostOf(url);
    if (host != QStringLiteral("mediafire.com"))
        return false;
    const QString path = url.path();
    return path.startsWith(QStringLiteral("/file/")) || path.startsWith(QStringLiteral("/file_premium/"))
           || path.startsWith(QStringLiteral("/view/")) || (path == QStringLiteral("/") && !url.query().isEmpty());
}

qint64 MediafirePlugin::parseSize(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"((\d+(?:[.,]\d+)?)\s*([KMGT]?)i?B)"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    if (!m.hasMatch())
        return -1;
    double value = m.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
    const QString unit = m.captured(2).toUpper();
    const int power = unit == QStringLiteral("K") ? 1 : unit == QStringLiteral("M") ? 2 : unit == QStringLiteral("G") ? 3
                                                     : unit == QStringLiteral("T") ? 4 : 0;
    for (int i = 0; i < power; ++i)
        value *= 1024.0;
    return qint64(value);
}

MediafirePlugin::PageInfo MediafirePlugin::parsePage(const Net::Response &r, const QUrl &source)
{
    PageInfo info;
    const QString html = r.text();
    if (r.status == 404 || r.finalUrl.path().contains(QStringLiteral("error.php"))
        || html.contains(QStringLiteral("File Removed for Violation")) || html.contains(QStringLiteral("has been removed"))) {
        info.offline = true;
        return info;
    }
    static const QRegularExpression scrambled(QStringLiteral(R"re(data-scrambled-url="([^"]+)")re"));
    static const QRegularExpression direct(QStringLiteral(R"re(href="(https?://download\d*\.mediafire\.com/[^"]+)")re"));
    auto m = direct.match(html);
    if (m.hasMatch()) {
        info.direct = QUrl(QTextDocumentFragment::fromHtml(m.captured(1)).toPlainText());
    } else if ((m = scrambled.match(html)).hasMatch()) {
        info.direct = QUrl(QString::fromUtf8(QByteArray::fromBase64(m.captured(1).toLatin1())));
    }
    static const QRegularExpression name(QStringLiteral(R"(<div class="filename">\s*([^<]+?)\s*</div>)"));
    static const QRegularExpression ogTitle(QStringLiteral(R"re(<meta property="og:title" content="([^"]+)")re"));
    if ((m = name.match(html)).hasMatch() || (m = ogTitle.match(html)).hasMatch())
        info.name = LinkUtils::sanitizeFileName(QTextDocumentFragment::fromHtml(m.captured(1)).toPlainText());
    if (info.name.isEmpty()) {
        // /file/<clave>/<nombre>/file
        const QStringList parts = source.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 3)
            info.name = LinkUtils::sanitizeFileName(QUrl::fromPercentEncoding(parts[2].toUtf8()));
    }
    static const QRegularExpression size(QStringLiteral(R"(Download\s*\(([^)]+)\))"));
    if ((m = size.match(html)).hasMatch())
        info.size = parseSize(m.captured(1));
    return info;
}

void MediafirePlugin::check(const LinkRequest &request, CheckFn done)
{
    const QUrl source = request.url;
    Net::get(source, this, [done, source](const Net::Response &r) {
        const PageInfo info = parsePage(r, source);
        CheckResult result;
        result.name = info.name;
        result.size = info.size;
        result.availability = info.offline ? Availability::Offline
                              : info.direct.isValid() ? Availability::Online
                                                      : Availability::NeedsBrowser;
        done(result);
    });
}

void MediafirePlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    Q_UNUSED(status)
    const QUrl source = request.url;
    const QString name = request.name;
    Net::get(source, this, [done, source, name](const Net::Response &r) {
        const PageInfo info = parsePage(r, source);
        if (info.offline) {
            done(ResolveResult::offline());
            return;
        }
        if (!info.direct.isValid()) {
            done(ResolveResult::failure(tr("No se encontró el botón de descarga de MediaFire")));
            return;
        }
        ResolveResult result = ResolveResult::http(info.direct, name.isEmpty() ? info.name : name,
                                                   {{QStringLiteral("Referer"), source.toString()}});
        result.rejectHtml = true;
        done(result);
    });
}
