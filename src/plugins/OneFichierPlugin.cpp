#include "OneFichierPlugin.h"

#include "core/LinkUtils.h"
#include "core/Net.h"
#include "plugins/MediafirePlugin.h"

#include <QPointer>
#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrlQuery>

namespace {
QString plain(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().trimmed();
}
} // namespace

QStringList OneFichierPlugin::hosts()
{
    static const QStringList list = {
        QStringLiteral("1fichier.com"),    QStringLiteral("alterupload.com"), QStringLiteral("cjoint.net"),
        QStringLiteral("desfichiers.com"), QStringLiteral("dfichiers.com"),   QStringLiteral("dl4free.com"),
        QStringLiteral("megadl.fr"),       QStringLiteral("mesfichiers.org"), QStringLiteral("piecejointe.net"),
        QStringLiteral("pjointe.com"),     QStringLiteral("tenvoi.com"),
    };
    return list;
}

bool OneFichierPlugin::canHandle(const QUrl &url) const
{
    return !normalize(url).isEmpty();
}

QUrl OneFichierPlugin::normalize(const QUrl &url)
{
    const QString host = LinkUtils::hostOf(url);
    for (const QString &h : hosts()) {
        if (host != h && !host.endsWith(QLatin1Char('.') + h))
            continue;
        // <id>.1fichier.com (formato antiguo) o 1fichier.com/?<id>
        QString id = host == h ? QString() : host.left(host.size() - h.size() - 1);
        if (id.isEmpty()) {
            const QString q = url.query();
            id = q.section(QLatin1Char('&'), 0, 0);
        }
        static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9]{5,}$"));
        if (!valid.match(id).hasMatch())
            return {};
        return QUrl(QStringLiteral("https://1fichier.com/?") + id);
    }
    return {};
}

OneFichierPlugin::PageState OneFichierPlugin::parseState(const QString &html)
{
    PageState s;
    static const QRegularExpression offline(
        QStringLiteral(R"((?:File not found !\s*<|>\s*The requested file (?:has been deleted|do(?:es)? not exist)|Le fichier demandé n'existe pas))"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression premium(QStringLiteral(R"(is not possible to unregistered users|need a subscription)"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression wait(QStringLiteral(R"(You must wait\s*(\d+)\s*minutes?)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression limit(QStringLiteral(R"(Free download in\s*\S*\s*(\d+)\s*(s|sec|seconds?|m|min|minutes?)?)"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression busy(
        QStringLiteral(R"(Without subscription, you can only download one file at|Our services are in maintenance|temporarily limited due to high demand)"),
        QRegularExpression::CaseInsensitiveOption);
    s.offline = offline.match(html).hasMatch();
    s.premiumOnly = premium.match(html).hasMatch();
    QRegularExpressionMatch m;
    if ((m = wait.match(html)).hasMatch()) {
        s.waitSeconds = m.captured(1).toInt() * 60 + 15;
    } else if ((m = limit.match(html)).hasMatch()) {
        const int n = m.captured(1).toInt();
        s.waitSeconds = m.captured(2).startsWith(QLatin1Char('s'), Qt::CaseInsensitive) ? n + 5 : n * 60 + 15;
    } else if (busy.match(html).hasMatch()) {
        s.waitSeconds = 5 * 60;
    }
    // Nombre y tamaño: tabla de la página o <title>
    static const QRegularExpression nameBold(QStringLiteral(R"(<td[^>]*class="normal"[^>]*>\s*<span[^>]*font-weight:\s*bold[^>]*>([^<]+)</span>)"));
    static const QRegularExpression title(QStringLiteral(R"(<title>\s*(?:1fichier\.com:\s*)?([^<]+?)\s*(?:-\s*1fichier)?\s*</title>)"),
                                          QRegularExpression::CaseInsensitiveOption);
    if ((m = nameBold.match(html)).hasMatch())
        s.name = LinkUtils::sanitizeFileName(plain(m.captured(1)));
    else if ((m = title.match(html)).hasMatch() && m.captured(1).contains(QLatin1Char('.')))
        s.name = LinkUtils::sanitizeFileName(plain(m.captured(1)));
    static const QRegularExpression size(QStringLiteral(R"((\d+(?:[.,]\d+)?)\s*(?:KB|MB|GB|TB|Ko|Mo|Go|To)\b)"),
                                         QRegularExpression::CaseInsensitiveOption);
    if ((m = size.match(html)).hasMatch()) {
        QString t = m.captured(0);
        t.replace(QStringLiteral("o"), QStringLiteral("B")).replace(QStringLiteral("O"), QStringLiteral("B"));
        s.size = MediafirePlugin::parseSize(t);
    }
    return s;
}

void OneFichierPlugin::check(const LinkRequest &request, CheckFn done)
{
    Net::get(normalize(request.url), this, [done](const Net::Response &r) {
        CheckResult result;
        const PageState s = parseState(r.text());
        result.name = s.name;
        result.size = s.size;
        result.availability = r.status == 404 || s.offline ? Availability::Offline
                              : r.ok()                     ? Availability::Online
                                                           : Availability::Unknown;
        done(result);
    });
}

void OneFichierPlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    const QUrl page = normalize(request.url);
    const QString name = request.name;
    QPointer<OneFichierPlugin> self(this);
    auto waitResult = [](int seconds) {
        ResolveResult r;
        r.kind = ResolveResult::Wait;
        r.waitSeconds = seconds;
        return r;
    };
    Net::get(page, this, [self, page, name, status, done, waitResult](const Net::Response &r) {
        if (!self)
            return;
        const QString html = r.text();
        const PageState s = parseState(html);
        if (r.status == 404 || s.offline) {
            done(ResolveResult::offline());
            return;
        }
        if (!r.ok()) {
            done(ResolveResult::failure(tr("1fichier no respondió (%1)").arg(r.status)));
            return;
        }
        if (s.waitSeconds > 0) {
            done(waitResult(s.waitSeconds));
            return;
        }
        // Formulario de descarga gratuita: action="https://1fichier.com/?<id>..."
        static const QRegularExpression form(QStringLiteral(R"re(<form\b[^>]*action="(https://1fichier\.com/\?[^"]+)"[^>]*>(.*?)</form>)re"),
                                             QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
        const QRegularExpressionMatch fm = form.match(html);
        if (!fm.hasMatch()) {
            done(s.premiumOnly ? ResolveResult::failure(tr("1fichier solo permite descargar este archivo con cuenta premium"), false)
                               : ResolveResult::failure(tr("No se encontró el formulario de descarga de 1fichier")));
            return;
        }
        static const QRegularExpression input(QStringLiteral(R"(<input\b[^>]*>)"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression attrName(QStringLiteral(R"(\bname=["']([^"']+)["'])"));
        static const QRegularExpression attrValue(QStringLiteral(R"(\bvalue=["']([^"']*)["'])"));
        QUrlQuery post;
        bool needsPassword = false;
        auto it = input.globalMatch(fm.captured(2));
        while (it.hasNext()) {
            const QString tag = it.next().captured(0);
            const QString key = attrName.match(tag).captured(1);
            if (key.isEmpty() || key == QStringLiteral("save") || key == QStringLiteral("dl_no_ssl"))
                continue;
            if (key == QStringLiteral("pass")) {
                needsPassword = true;
                continue;
            }
            post.addQueryItem(key, plain(attrValue.match(tag).captured(1)));
        }
        if (needsPassword) {
            done(ResolveResult::failure(tr("El archivo de 1fichier está protegido con contraseña"), false));
            return;
        }
        post.addQueryItem(QStringLiteral("dl_no_ssl"), QStringLiteral("on"));
        status(LinkState::Resolving, tr("Pidiendo el enlace de descarga a 1fichier..."));
        const QUrl action(plain(fm.captured(1)));
        Net::post(action, post.toString(QUrl::FullyEncoded).toUtf8(), "application/x-www-form-urlencoded", self,
                  [page, name, s, done, waitResult](const Net::Response &r2) {
                      const QString html2 = r2.text();
                      const PageState s2 = parseState(html2);
                      if (s2.waitSeconds > 0) {
                          done(waitResult(s2.waitSeconds));
                          return;
                      }
                      static const QRegularExpression start(QStringLiteral(R"re(<a\s+href="([^"]+)"[^>]*>\s*Start your download\s*</a>)re"),
                                                            QRegularExpression::CaseInsensitiveOption);
                      static const QRegularExpression cdn(QStringLiteral(R"re(href="(https?://[a-z0-9-]+\.1fichier\.com/[A-Za-z0-9]{6,}[^"]*)")re"),
                                                          QRegularExpression::CaseInsensitiveOption);
                      QRegularExpressionMatch m = start.match(html2);
                      if (!m.hasMatch())
                          m = cdn.match(html2);
                      if (!m.hasMatch()) {
                          done(ResolveResult::failure(r2.ok() ? tr("1fichier no dio el enlace de descarga")
                                                              : tr("1fichier no respondió (%1)").arg(r2.status)));
                          return;
                      }
                      ResolveResult result = ResolveResult::http(QUrl(plain(m.captured(1))), name.isEmpty() ? s.name : name,
                                                                 {{QStringLiteral("Referer"), page.toString()}});
                      result.rejectHtml = true;
                      result.maxChunks = 1; // sin cuenta, una sola conexión
                      done(result);
                  },
                  {{QStringLiteral("Referer"), page.toString()}});
    });
}
