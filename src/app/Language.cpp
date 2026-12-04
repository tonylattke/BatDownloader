#include "Language.h"

#include "Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QXmlStreamReader>

namespace {
QString contextKey(const QString &context, const QString &source)
{
    return context + QChar(0x1F) + source;
}
} // namespace

bool TsTranslator::loadTs(const QString &path, const QString &language)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    m_language = language;
    QXmlStreamReader r(&f);
    QString context, source;
    Entry entry;
    bool unfinished = false;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const auto name = r.name();
            if (name == QLatin1String("name")) {
                context = r.readElementText();
            } else if (name == QLatin1String("message")) {
                source.clear();
                entry = Entry();
                unfinished = false;
            } else if (name == QLatin1String("source")) {
                source = r.readElementText();
            } else if (name == QLatin1String("translation")) {
                const QString type = r.attributes().value(QLatin1String("type")).toString();
                unfinished = type == QLatin1String("unfinished");
                // Sin <numerusform> el texto va directamente dentro de <translation>
                while (!r.atEnd()) {
                    r.readNext();
                    if (r.isCharacters())
                        entry.text += r.text();
                    else if (r.isStartElement() && r.name() == QLatin1String("numerusform"))
                        entry.forms << r.readElementText();
                    else if (r.isEndElement() && r.name() == QLatin1String("translation"))
                        break;
                }
                if (!entry.forms.isEmpty())
                    entry.text.clear();
            }
        } else if (r.isEndElement() && r.name() == QLatin1String("message")) {
            const bool empty = entry.text.trimmed().isEmpty() && entry.forms.isEmpty();
            if (!source.isEmpty() && !empty && !unfinished) {
                m_byContext.insert(contextKey(context, source), entry);
                if (!m_bySource.contains(source))
                    m_bySource.insert(source, entry);
            }
        }
    }
    return !r.hasError() && !m_bySource.isEmpty();
}

QString TsTranslator::pick(const Entry &e, int n) const
{
    if (e.forms.isEmpty())
        return e.text;
    // Inglés (y las demás lenguas con dos formas): singular solo para 1
    if (n == 1 || e.forms.size() == 1)
        return e.forms.first();
    return e.forms.value(1, e.forms.first());
}

QString TsTranslator::translate(const char *context, const char *sourceText, const char *disambiguation, int n) const
{
    Q_UNUSED(disambiguation)
    if (!sourceText)
        return {};
    const QString source = QString::fromUtf8(sourceText);
    auto it = m_byContext.constFind(contextKey(QString::fromUtf8(context), source));
    if (it == m_byContext.constEnd()) {
        it = m_bySource.constFind(source);
        if (it == m_bySource.constEnd())
            return {}; // sin traducción: Qt usa el texto original
    }
    return pick(*it, n);
}

namespace Language {

QList<Info> available()
{
    return {{QStringLiteral("es"), QStringLiteral("Español")}, {QStringLiteral("en"), QStringLiteral("English")}};
}

QString current()
{
    const QString code = Settings::instance()->value(QStringLiteral("ui/language")).toString();
    for (const Info &info : available())
        if (info.code == code)
            return code;
    return QStringLiteral("es");
}

void install(QCoreApplication *app)
{
    const QString code = current();
    QLocale::setDefault(QLocale(code));

    // Textos propios de Qt (botones Sí/No, diálogos de archivos...): junto al
    // ejecutable (windeployqt) o en la instalación de Qt
    auto *qt = new QTranslator(app);
    const QStringList dirs = {QCoreApplication::applicationDirPath() + QStringLiteral("/translations"),
                              QLibraryInfo::path(QLibraryInfo::TranslationsPath)};
    for (const QString &dir : dirs) {
        if (qt->load(QStringLiteral("qtbase_") + code, dir)) {
            QCoreApplication::installTranslator(qt);
            break;
        }
    }

    if (code == QStringLiteral("es"))
        return; // el código ya está en español
    auto *own = new TsTranslator(app);
    if (own->loadTs(QStringLiteral(":/i18n/batdownloader_%1.ts").arg(code), code))
        QCoreApplication::installTranslator(own);
}

} // namespace Language
