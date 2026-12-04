#include "LinkUtils.h"

#include <QCoreApplication>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace LinkUtils {

QStringList extractUrls(const QString &text)
{
    static const QRegularExpression re(QStringLiteral(R"((?:https?|ftp)://[^\s<>"'\]\[{}|\\^`]+)"),
                                       QRegularExpression::CaseInsensitiveOption);
    QStringList result;
    QSet<QString> seen;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        QString url = it.next().captured(0);
        // Puntuación pegada al final de una frase o de un paréntesis
        while (!url.isEmpty() && QStringLiteral(".,;:!?)").contains(url.back())) {
            if (url.back() == QLatin1Char(')') && url.count(QLatin1Char('(')) >= url.count(QLatin1Char(')')))
                break;
            url.chop(1);
        }
        if (url.isEmpty() || seen.contains(url))
            continue;
        seen.insert(url);
        result << url;
    }
    return result;
}

QString hostOf(const QUrl &url)
{
    QString host = url.host().toLower();
    if (host.startsWith(QStringLiteral("www.")))
        host.remove(0, 4);
    return host;
}

QString fileNameFromUrl(const QUrl &url)
{
    const QStringList parts = url.path(QUrl::FullyDecoded).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString name = parts.isEmpty() ? QString() : parts.last();
    // rapidgator.net/file/<id>/nombre.rar.html, ddownload.com/<id>/nombre.zip.html
    static const QRegularExpression html(QStringLiteral(R"(^(.+\.[A-Za-z0-9]{1,5})\.html?$)"),
                                         QRegularExpression::CaseInsensitiveOption);
    const auto m = html.match(name);
    if (m.hasMatch())
        name = m.captured(1);
    name = sanitizeFileName(name);
    if (name.isEmpty())
        name = hostOf(url);
    return name;
}

QString parseContentDisposition(const QByteArray &header)
{
    if (header.isEmpty())
        return {};
    const QString h = QString::fromLatin1(header);
    // RFC 5987: filename*=UTF-8''nombre%20codificado
    static const QRegularExpression ext(QStringLiteral(R"(filename\*\s*=\s*([^']*)'[^']*'([^;]+))"),
                                        QRegularExpression::CaseInsensitiveOption);
    auto m = ext.match(h);
    if (m.hasMatch()) {
        QByteArray raw = QByteArray::fromPercentEncoding(m.captured(2).trimmed().toLatin1());
        const QString charset = m.captured(1).trimmed().toLower();
        QString name = charset == QStringLiteral("iso-8859-1") ? QString::fromLatin1(raw) : QString::fromUtf8(raw);
        name.remove(QLatin1Char('"'));
        return sanitizeFileName(name);
    }
    static const QRegularExpression quoted(QStringLiteral(R"re(filename\s*=\s*"([^"]*)")re"),
                                           QRegularExpression::CaseInsensitiveOption);
    m = quoted.match(h);
    QString name;
    if (m.hasMatch()) {
        name = m.captured(1);
    } else {
        static const QRegularExpression plain(QStringLiteral(R"(filename\s*=\s*([^;]+))"),
                                              QRegularExpression::CaseInsensitiveOption);
        m = plain.match(h);
        if (!m.hasMatch())
            return {};
        name = m.captured(1).trimmed();
    }
    // Muchos servidores mandan UTF-8 sin declararlo
    const QByteArray bytes = name.toLatin1();
    const QString utf8 = QString::fromUtf8(bytes);
    if (!utf8.contains(QChar::ReplacementCharacter))
        name = utf8;
    if (name.contains(QLatin1Char('%')))
        name = QString::fromUtf8(QByteArray::fromPercentEncoding(name.toUtf8()));
    return sanitizeFileName(name);
}

QString sanitizeFileName(const QString &name)
{
    QString out;
    out.reserve(name.size());
    for (const QChar c : name) {
        if (c.unicode() < 32 || QStringLiteral("<>:\"/\\|?*").contains(c))
            out += QLatin1Char('_');
        else
            out += c;
    }
    out = out.trimmed();
    // Windows no admite nombres que terminan en punto o espacio
    while (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    if (out.size() > 200) {
        const QFileInfo fi(out);
        const QString suffix = fi.completeSuffix().size() <= 12 ? fi.completeSuffix() : fi.suffix();
        out = out.left(200 - suffix.size() - 1) + QLatin1Char('.') + suffix;
    }
    return out;
}

QString uniqueFileName(const QString &dir, const QString &name)
{
    QDir d(dir);
    if (!d.exists(name) && !d.exists(name + QStringLiteral(".part")))
        return name;
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName();
    const QString suffix = fi.suffix().isEmpty() ? QString() : QLatin1Char('.') + fi.suffix();
    for (int i = 1; i < 10000; ++i) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(suffix);
        if (!d.exists(candidate) && !d.exists(candidate + QStringLiteral(".part")))
            return candidate;
    }
    return name;
}

namespace {
struct VolumeMatch {
    bool matched = false;
    QString base;  // sin sufijo de volumen ni extensión
    QString key;   // identifica el conjunto (base + tipo)
    int index = 0; // 1 = primer volumen
};

VolumeMatch matchVolume(const QString &fileName)
{
    const QString lower = fileName.toLower();
    VolumeMatch v;
    static const QRegularExpression partRar(QStringLiteral(R"(^(.*)\.part0*(\d+)\.rar$)"));
    static const QRegularExpression oldRar(QStringLiteral(R"(^(.*)\.r(\d{2,3})$)"));
    static const QRegularExpression rar(QStringLiteral(R"(^(.*)\.rar$)"));
    static const QRegularExpression split(QStringLiteral(R"(^(.*)\.(7z|zip|rar|tar)\.(\d{3})$)"));
    static const QRegularExpression zipPart(QStringLiteral(R"(^(.*)\.z(\d{2})$)"));
    static const QRegularExpression single(QStringLiteral(R"(^(.*)\.(zip|7z|tar|tar\.gz|tgz|tar\.bz2|tbz2|tar\.xz|txz)$)"));

    auto take = [&](const QRegularExpressionMatch &m, const QString &kind, int index) {
        v.matched = true;
        v.base = fileName.left(m.capturedLength(1));
        v.key = m.captured(1) + QLatin1Char('|') + kind;
        v.index = index;
    };
    QRegularExpressionMatch m;
    if ((m = partRar.match(lower)).hasMatch()) {
        take(m, QStringLiteral("rar"), m.captured(2).toInt());
    } else if ((m = rar.match(lower)).hasMatch()) {
        take(m, QStringLiteral("rar"), 1);
    } else if ((m = oldRar.match(lower)).hasMatch()) {
        // nombre.rar es el primero; .r00, .r01... los siguientes
        take(m, QStringLiteral("rar"), m.captured(2).toInt() + 2);
    } else if ((m = split.match(lower)).hasMatch()) {
        take(m, m.captured(2) + QStringLiteral(".split"), m.captured(3).toInt());
    } else if ((m = zipPart.match(lower)).hasMatch()) {
        // nombre.z01, .z02... y el último es nombre.zip, que 7-Zip abre primero
        take(m, QStringLiteral("zip"), m.captured(2).toInt() + 1);
    } else if ((m = single.match(lower)).hasMatch()) {
        const QString kind = m.captured(2);
        // nombre.zip es el primero en una zip partida (.z01...), y único si no
        take(m, kind, kind == QStringLiteral("zip") ? 0 : 1);
    }
    return v;
}
} // namespace

QString packageNameFromFile(const QString &fileName)
{
    const VolumeMatch v = matchVolume(fileName);
    if (v.matched)
        return v.base;
    const QFileInfo fi(fileName);
    const QString base = fi.completeBaseName();
    return base.isEmpty() ? fileName : base;
}

bool isArchiveFile(const QString &fileName)
{
    return matchVolume(fileName).matched;
}

QList<ArchiveSet> findArchives(const QStringList &paths)
{
    struct Group {
        QString base;
        QList<QPair<int, QString>> volumes;
    };
    QHash<QString, Group> groups;
    QStringList order;
    for (const QString &path : paths) {
        const QFileInfo fi(path);
        const VolumeMatch v = matchVolume(fi.fileName());
        if (!v.matched)
            continue;
        const QString key = fi.absolutePath().toLower() + QLatin1Char('/') + v.key;
        if (!groups.contains(key)) {
            groups.insert(key, Group{v.base, {}});
            order << key;
        }
        groups[key].volumes.append({v.index, path});
    }
    QList<ArchiveSet> result;
    for (const QString &key : std::as_const(order)) {
        Group g = groups.value(key);
        std::sort(g.volumes.begin(), g.volumes.end(),
                  [](const QPair<int, QString> &a, const QPair<int, QString> &b) { return a.first < b.first; });
        ArchiveSet set;
        set.baseName = g.base;
        set.first = g.volumes.first().second;
        for (const auto &vol : std::as_const(g.volumes))
            set.volumes << vol.second;
        // Sin el primer volumen 7-Zip no puede empezar
        const int firstIndex = g.volumes.first().first;
        if (firstIndex > 1)
            continue;
        result << set;
    }
    return result;
}

QString formatBytes(qint64 bytes)
{
    if (bytes < 0)
        return QCoreApplication::translate("LinkUtils", "Desconocido");
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = double(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    const QLocale locale;
    if (unit == 0)
        return QStringLiteral("%1 B").arg(bytes);
    const int decimals = value >= 100 ? 1 : (value >= 10 ? 2 : 3);
    return QStringLiteral("%1 %2").arg(locale.toString(value, 'f', decimals), QString::fromLatin1(units[unit]));
}

QString formatSpeed(double bytesPerSecond)
{
    if (bytesPerSecond <= 0)
        return {};
    return formatBytes(qint64(bytesPerSecond)) + QStringLiteral("/s");
}

QString formatEta(qint64 seconds)
{
    if (seconds < 0)
        return {};
    const qint64 d = seconds / 86400;
    const qint64 h = (seconds % 86400) / 3600;
    const qint64 m = (seconds % 3600) / 60;
    const qint64 s = seconds % 60;
    if (d > 0)
        return QStringLiteral("%1d %2h").arg(d).arg(h);
    if (h > 0)
        return QStringLiteral("%1h %2m").arg(h).arg(m, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1m %2s").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

QStringList regexLines(const QString &text)
{
    QStringList out;
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QStringLiteral("##")))
            continue;
        out << line;
    }
    return out;
}

QStringList nonEmptyLines(const QString &text)
{
    QStringList out;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        QString l = line;
        if (l.endsWith(QLatin1Char('\r')))
            l.chop(1);
        if (!l.trimmed().isEmpty() && !out.contains(l))
            out << l;
    }
    return out;
}

} // namespace LinkUtils
