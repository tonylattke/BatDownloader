#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QTranslator>

class QCoreApplication;

// Idioma de la interfaz. Los textos del código están en español (idioma por
// defecto); las demás lenguas se leen de translations/batdownloader_<código>.ts,
// incluido en los recursos. El .ts se puede editar con Qt Linguist o actualizar
// con lupdate. El cambio de idioma se aplica al reiniciar la aplicación.
namespace Language {

struct Info {
    QString code;  // "es", "en"
    QString name;  // en su propio idioma: "Español", "English"
};

QList<Info> available();
QString current();            // el guardado en Opciones (por defecto "es")
void install(QCoreApplication *app);

} // namespace Language

// QTranslator que lee directamente un archivo .ts de Qt Linguist. Busca primero
// por contexto + texto y, si no, solo por el texto: así una traducción sirve
// aunque el contexto del .ts no coincida exactamente con el de lupdate.
class TsTranslator : public QTranslator
{
    Q_OBJECT
public:
    using QTranslator::QTranslator;

    bool loadTs(const QString &path, const QString &language);
    QString translate(const char *context, const char *sourceText, const char *disambiguation = nullptr,
                      int n = -1) const override;
    bool isEmpty() const override { return m_bySource.isEmpty(); }
    QString languageCode() const { return m_language; }
    int size() const { return int(m_bySource.size()); }

private:
    struct Entry {
        QString text;        // traducción simple
        QStringList forms;   // formas de plural (%n)
    };
    QString pick(const Entry &e, int n) const;

    QHash<QString, Entry> m_bySource;            // texto original
    QHash<QString, Entry> m_byContext;           // "contexto\x1Ftexto"
    QString m_language;
};
