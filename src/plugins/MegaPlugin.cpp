#include "MegaPlugin.h"

#include "core/LinkUtils.h"
#include "core/Net.h"
#include "plugins/MegaCrypto.h"

#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>
#include <QUrlQuery>

namespace {
const QString kApi = QStringLiteral("https://g.api.mega.co.nz/cs");

QString toBase64Url(const QByteArray &data)
{
    return QString::fromLatin1(data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

} // namespace

bool MegaPlugin::canHandle(const QUrl &url) const
{
    const QString host = LinkUtils::hostOf(url);
    if (host != QStringLiteral("mega.nz") && host != QStringLiteral("mega.co.nz") && host != QStringLiteral("mega.io"))
        return false;
    return parse(url).valid;
}

MegaPlugin::Link MegaPlugin::parse(const QUrl &url)
{
    Link link;
    const QString path = url.path();
    const QString fragment = url.fragment(QUrl::FullyDecoded);
    static const QRegularExpression newFile(QStringLiteral(R"(^/(?:file|embed)/([A-Za-z0-9_-]{8}))"));
    static const QRegularExpression newFolder(QStringLiteral(R"(^/folder/([A-Za-z0-9_-]{8}))"));
    QRegularExpressionMatch m;
    if ((m = newFile.match(path)).hasMatch()) {
        link.id = m.captured(1);
        link.key = MegaCrypto::fromBase64Url(fragment.section(QLatin1Char('/'), 0, 0));
    } else if ((m = newFolder.match(path)).hasMatch()) {
        link.folder = true;
        link.id = m.captured(1);
        // #<clave>[/file/<id>|/folder/<id>]
        const QStringList parts = fragment.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        link.key = MegaCrypto::fromBase64Url(parts.value(0));
        if (parts.size() >= 3 && parts[1] == QStringLiteral("file"))
            link.node = parts[2];
        else if (parts.size() >= 3 && parts[1] == QStringLiteral("folder"))
            link.subfolder = parts[2];
    } else if (fragment.startsWith(QStringLiteral("!"))) {
        // Formato antiguo: #!<id>!<clave>
        const QStringList parts = fragment.split(QLatin1Char('!'));
        link.id = parts.value(1);
        link.key = MegaCrypto::fromBase64Url(parts.value(2));
    } else if (fragment.startsWith(QStringLiteral("F!"))) {
        // #F!<id>!<clave>[!<subcarpeta>]
        const QStringList parts = fragment.split(QLatin1Char('!'));
        link.folder = true;
        link.id = parts.value(1);
        link.key = MegaCrypto::fromBase64Url(parts.value(2));
        link.subfolder = parts.value(3);
    }
    link.valid = !link.id.isEmpty() && (link.folder ? link.key.size() == 16 : link.key.size() == 32);
    return link;
}

QString MegaPlugin::errorText(int error)
{
    switch (error) {
    case -2: return tr("MEGA: petición no válida");
    case -3: case -4: return tr("MEGA está saturado, se reintentará");
    case -9: return tr("El archivo o la carpeta de MEGA no existe");
    case -11: return tr("MEGA: acceso denegado");
    case -14: return tr("Clave de MEGA incorrecta");
    case -16: return tr("MEGA ha bloqueado este archivo");
    case -17: return tr("Se ha superado la cuota de transferencia de MEGA");
    case -18: return tr("MEGA no está disponible temporalmente");
    default: return tr("Error de MEGA (%1)").arg(error);
    }
}

bool MegaPlugin::isOfflineError(int error)
{
    return error == -9 || error == -16 || error == -11 || error == -14;
}

void MegaPlugin::api(const QJsonObject &command, const QString &folderId, ApiFn done, int attempt)
{
    static quint32 sequence = QRandomGenerator::global()->generate();
    QUrl url(kApi);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("id"), QString::number(sequence++));
    if (!folderId.isEmpty())
        q.addQueryItem(QStringLiteral("n"), folderId);
    url.setQuery(q);
    const QByteArray body = QJsonDocument(QJsonArray{command}).toJson(QJsonDocument::Compact);
    QPointer<MegaPlugin> self(this);
    Net::post(url, body, "application/json", this, [self, command, folderId, done, attempt](const Net::Response &r) {
        if (!self)
            return;
        const QJsonDocument doc = QJsonDocument::fromJson(r.body);
        int error = 0;
        QJsonValue result;
        if (!r.ok()) {
            error = -3;
        } else if (doc.isArray() && !doc.array().isEmpty()) {
            result = doc.array().first();
            if (result.isDouble() && result.toInt() < 0)
                error = result.toInt();
            // {"e": -16, ...}: error dentro del objeto
            else if (result.isObject() && result.toObject().value(QStringLiteral("e")).toInt() < 0)
                error = result.toObject().value(QStringLiteral("e")).toInt();
        } else {
            // Un número suelto (-3, -9...) en lugar de la lista
            const int n = QString::fromLatin1(r.body).trimmed().toInt();
            error = n < 0 ? n : -3;
        }
        // Saturado: reintento con espera creciente
        if ((error == -3 || error == -4) && attempt < 4) {
            QTimer::singleShot(1000 * (1 << attempt), self, [self, command, folderId, done, attempt] {
                if (self)
                    self->api(command, folderId, done, attempt + 1);
            });
            return;
        }
        done(result, error);
    });
}

void MegaPlugin::listFolder(const Link &link, std::function<void(const QList<Node> &, const QString &)> done)
{
    const QJsonObject command{{QStringLiteral("a"), QStringLiteral("f")}, {QStringLiteral("c"), 1},
                              {QStringLiteral("r"), 1}, {QStringLiteral("ca"), 1}};
    api(command, link.id, [link, done](const QJsonValue &result, int error) {
        if (error < 0) {
            done({}, errorText(error));
            return;
        }
        QList<Node> nodes;
        for (const QJsonValue &v : result.toObject().value(QStringLiteral("f")).toArray()) {
            const QJsonObject o = v.toObject();
            Node n;
            n.handle = o.value(QStringLiteral("h")).toString();
            n.parent = o.value(QStringLiteral("p")).toString();
            n.type = o.value(QStringLiteral("t")).toInt();
            if (n.type != 0 && n.type != 1)
                continue;
            n.size = qint64(o.value(QStringLiteral("s")).toDouble(-1));
            n.key = MegaCrypto::decryptNodeKey(o.value(QStringLiteral("k")).toString(), link.key);
            bool ok = false;
            n.name = MegaCrypto::decryptName(o.value(QStringLiteral("a")).toString(), MegaCrypto::fileAesKey(n.key), &ok);
            if (!ok)
                continue; // clave que no corresponde (la de la carpeta es incorrecta)
            nodes << n;
        }
        if (nodes.isEmpty() && !result.toObject().value(QStringLiteral("f")).toArray().isEmpty()) {
            done({}, errorText(-14));
            return;
        }
        done(nodes, {});
    });
}

void MegaPlugin::crawl(const LinkRequest &request, CrawlFn done)
{
    const QUrl source = request.url;
    const Link link = parse(source);
    if (!link.valid) {
        done({}, tr("Enlace de MEGA no válido (falta la clave después de #)"));
        return;
    }
    if (!link.folder) {
        // Un archivo: nombre y tamaño sin pedir el enlace de descarga
        const QJsonObject command{{QStringLiteral("a"), QStringLiteral("g")}, {QStringLiteral("p"), link.id}};
        api(command, {}, [source, link, request, done](const QJsonValue &result, int error) {
            CrawledLink out;
            out.url = source.toString();
            out.pluginId = QStringLiteral("mega");
            out.packageName = request.packageName;
            if (error < 0) {
                out.name = request.name.isEmpty() ? link.id : request.name;
                out.availability = isOfflineError(error) ? Availability::Offline : Availability::Unknown;
                done({out}, {});
                return;
            }
            const QJsonObject o = result.toObject();
            out.name = LinkUtils::sanitizeFileName(MegaCrypto::decryptName(o.value(QStringLiteral("at")).toString(), MegaCrypto::fileAesKey(link.key)));
            out.size = qint64(o.value(QStringLiteral("s")).toDouble(-1));
            out.availability = out.name.isEmpty() ? Availability::Offline : Availability::Online;
            if (out.name.isEmpty())
                out.name = link.id;
            out.extra.insert(QStringLiteral("nameFromCrawler"), true);
            done({out}, {});
        });
        return;
    }
    listFolder(link, [source, link, request, done](const QList<Node> &nodes, const QString &error) {
        if (nodes.isEmpty()) {
            done({}, error.isEmpty() ? tr("La carpeta de MEGA está vacía") : error);
            return;
        }
        QHash<QString, Node> byHandle;
        for (const Node &n : nodes)
            byHandle.insert(n.handle, n);
        // Raíz: la carpeta cuyo padre no está en la lista (o la subcarpeta pedida)
        QString root = link.subfolder;
        if (root.isEmpty()) {
            for (const Node &n : nodes)
                if (n.type == 1 && !byHandle.contains(n.parent)) {
                    root = n.handle;
                    break;
                }
        }
        const QString rootName = byHandle.value(root).name;
        auto isInside = [&byHandle, root](const Node &n) {
            if (root.isEmpty())
                return true;
            QString p = n.parent;
            for (int depth = 0; depth < 64 && !p.isEmpty(); ++depth) {
                if (p == root)
                    return true;
                p = byHandle.value(p).parent;
            }
            return false;
        };
        const QString folderUrl = QStringLiteral("https://mega.nz/folder/%1#%2").arg(link.id, toBase64Url(link.key));
        QList<CrawledLink> links;
        for (const Node &n : nodes) {
            if (n.type != 0 || n.key.size() != 32)
                continue;
            if (!link.node.isEmpty() ? n.handle != link.node : !isInside(n))
                continue;
            CrawledLink out;
            out.url = folderUrl + QStringLiteral("/file/") + n.handle;
            out.name = LinkUtils::sanitizeFileName(n.name);
            out.size = n.size;
            out.availability = Availability::Online;
            out.pluginId = QStringLiteral("mega");
            out.packageName = request.packageName.isEmpty() ? (rootName.isEmpty() ? QStringLiteral("MEGA") : rootName)
                                                            : request.packageName;
            out.extra.insert(QStringLiteral("nameFromCrawler"), true);
            // La clave del archivo ya descifrada: al descargar no hay que volver a listar la carpeta
            out.extra.insert(QStringLiteral("megaKey"), QString::fromLatin1(n.key.toBase64()));
            links << out;
        }
        done(links, links.isEmpty() ? tr("No se encontraron archivos en la carpeta de MEGA") : QString());
    });
}

void MegaPlugin::check(const LinkRequest &request, CheckFn done)
{
    const Link link = parse(request.url);
    if (!link.valid) {
        CheckResult r;
        r.availability = Availability::Offline;
        done(r);
        return;
    }
    QByteArray key = link.key;
    QJsonObject command{{QStringLiteral("a"), QStringLiteral("g")}};
    QString folderId;
    if (link.folder) {
        key = QByteArray::fromBase64(request.extra.value(QStringLiteral("megaKey")).toString().toLatin1());
        command.insert(QStringLiteral("n"), link.node);
        folderId = link.id;
    } else {
        command.insert(QStringLiteral("p"), link.id);
    }
    api(command, folderId, [key, done](const QJsonValue &result, int error) {
        CheckResult r;
        if (error < 0) {
            r.availability = isOfflineError(error) ? Availability::Offline : Availability::Unknown;
            r.error = errorText(error);
            done(r);
            return;
        }
        const QJsonObject o = result.toObject();
        r.size = qint64(o.value(QStringLiteral("s")).toDouble(-1));
        if (key.size() == 32)
            r.name = MegaCrypto::decryptName(o.value(QStringLiteral("at")).toString(), MegaCrypto::fileAesKey(key));
        r.availability = Availability::Online;
        done(r);
    });
}

void MegaPlugin::resolve(const LinkRequest &request, StatusFn status, ResolveFn done)
{
    Q_UNUSED(status)
    const Link link = parse(request.url);
    if (!link.valid) {
        done(ResolveResult::failure(tr("Enlace de MEGA no válido (falta la clave después de #)"), false));
        return;
    }
    const QString name = request.name;
    QPointer<MegaPlugin> self(this);
    // Pide el enlace temporal de descarga y prepara el descifrado
    auto download = [self, done, name](const QJsonObject &command, const QString &folderId, const QByteArray &key32) {
        if (!self)
            return;
        self->api(command, folderId, [done, name, key32](const QJsonValue &result, int error) {
            if (error < 0) {
                if (isOfflineError(error))
                    done(ResolveResult::offline(errorText(error)));
                else if (error == -17) {
                    ResolveResult wait;
                    wait.kind = ResolveResult::Wait;
                    wait.waitSeconds = 30 * 60;
                    done(wait);
                } else
                    done(ResolveResult::failure(errorText(error)));
                return;
            }
            const QJsonObject o = result.toObject();
            const QString url = o.value(QStringLiteral("g")).toString();
            if (url.isEmpty()) {
                done(ResolveResult::failure(tr("MEGA no dio el enlace de descarga")));
                return;
            }
            QString fileName = name;
            if (fileName.isEmpty())
                fileName = LinkUtils::sanitizeFileName(MegaCrypto::decryptName(o.value(QStringLiteral("at")).toString(), MegaCrypto::fileAesKey(key32)));
            ResolveResult r = ResolveResult::http(QUrl(url), fileName);
            r.postProcessLabel = tr("Descifrando...");
            r.postProcess = [key32](const QString &input, const QString &output, std::atomic<qint64> *doneBytes,
                                    const std::atomic<bool> *cancel) {
                return MegaCrypto::decryptFile(input, output, key32, doneBytes, cancel);
            };
            done(r);
        });
    };
    const QJsonObject base{{QStringLiteral("a"), QStringLiteral("g")}, {QStringLiteral("g"), 1}, {QStringLiteral("ssl"), 2}};
    if (!link.folder) {
        QJsonObject command = base;
        command.insert(QStringLiteral("p"), link.id);
        download(command, {}, link.key);
        return;
    }
    if (link.node.isEmpty()) {
        done(ResolveResult::failure(tr("Esto es una carpeta de MEGA: añádela al Capturador para ver sus archivos"), false));
        return;
    }
    QJsonObject command = base;
    command.insert(QStringLiteral("n"), link.node);
    const QByteArray stored = QByteArray::fromBase64(request.extra.value(QStringLiteral("megaKey")).toString().toLatin1());
    if (stored.size() == 32) {
        download(command, link.id, stored);
        return;
    }
    // Enlace pegado a mano (.../folder/x#k/file/y): se busca la clave del archivo en la carpeta
    listFolder(link, [download, command, link, done](const QList<Node> &nodes, const QString &error) {
        for (const Node &n : nodes) {
            if (n.handle == link.node && n.key.size() == 32) {
                download(command, link.id, n.key);
                return;
            }
        }
        done(nodes.isEmpty() && !error.isEmpty() ? ResolveResult::failure(error)
                                                 : ResolveResult::offline(errorText(-9)));
    });
}
