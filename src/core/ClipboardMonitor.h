#pragma once

#include <QObject>
#include <QSet>
#include <QStringList>

// Vigila el portapapeles: cada texto copiado con enlaces nuevos se envía al
// Capturador de Enlaces (como el "monitor del portapapeles" de JDownloader).
class ClipboardMonitor : public QObject
{
    Q_OBJECT
public:
    explicit ClipboardMonitor(QObject *parent = nullptr);
    void setEnabled(bool enabled);
    bool isEnabled() const { return m_enabled; }
    // Texto puesto por la propia aplicación (no debe volver a capturarse)
    void ignoreNext(const QString &text) { m_last = text; }

Q_SIGNALS:
    // text = lo copiado; urls = solo los enlaces que no se habían capturado ya
    void linksFound(const QString &text, const QStringList &urls);

private:
    void onChanged();
    bool m_enabled = false;
    QString m_last;
    QSet<QString> m_seen; // enlaces ya capturados en esta sesión
};
