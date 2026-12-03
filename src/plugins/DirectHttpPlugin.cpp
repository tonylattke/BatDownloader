#include "DirectHttpPlugin.h"

#include "core/LinkUtils.h"
#include "core/Net.h"

#include <QRegularExpression>

bool DirectHttpPlugin::canHandle(const QUrl &url) const
{
    const QString scheme = url.scheme().toLower();
    return scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
}

QVariantMap DirectHttpPlugin::headersOf(const LinkRequest &request)
{
    return request.extra.value(QStringLiteral("headers")).toMap();
}

void DirectHttpPlugin::check(const LinkRequest &request, CheckFn done)
{
    Net::probe(request.url, this, [done, request](const Net::Response &r) {
        CheckResult result;
        if (r.status == 404 || r.status == 410) {
            result.availability = Availability::Offline;
            done(result);
            return;
        }
        const QByteArray type = r.header("Content-Type").toLower();
        const QString disposition = LinkUtils::parseContentDisposition(r.header("Content-Disposition"));
        if (!r.ok() || (type.startsWith("text/html") && disposition.isEmpty())) {
            // Una página (o Cloudflare): la descarga necesita el navegador
            result.availability = Availability::NeedsBrowser;
            result.name = request.name.isEmpty() ? LinkUtils::fileNameFromUrl(request.url) : request.name;
            done(result);
            return;
        }
        result.availability = Availability::Online;
        result.name = !disposition.isEmpty() ? disposition
                      : !request.name.isEmpty() ? request.name
                                                 : LinkUtils::fileNameFromUrl(r.finalUrl.isValid() ? r.finalUrl : request.url);
        const QByteArray range = r.header("Content-Range");
        static const QRegularExpression total(QStringLiteral(R"(/\s*(\d+))"));
        const auto m = total.match(QString::fromLatin1(range));
        if (m.hasMatch())
            result.size = m.captured(1).toLongLong();
        else if (r.status == 200)
            result.size = r.header("Content-Length").toLongLong();
        done(result);
    }, headersOf(request));
}

void DirectHttpPlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    Q_UNUSED(status)
    ResolveResult r = ResolveResult::http(request.url, request.name, headersOf(request));
    r.rejectHtml = !request.extra.value(QStringLiteral("allowHtml")).toBool();
    if (request.extra.contains(QStringLiteral("maxChunks")))
        r.maxChunks = request.extra.value(QStringLiteral("maxChunks")).toInt();
    done(r);
}
