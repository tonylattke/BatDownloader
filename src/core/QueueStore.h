#pragma once

#include <QObject>
#include <QTimer>

class PackageModel;

// Guarda la lista de Descargas y la del Capturador en JSON (datos de la
// aplicación). Escribe poco después de cada cambio y cada 30 s mientras hay
// progreso, siempre con QSaveFile para no dejar el archivo a medias.
class QueueStore : public QObject
{
    Q_OBJECT
public:
    QueueStore(PackageModel *downloads, PackageModel *grabber, QObject *parent = nullptr);

    void load();
    void save();
    void scheduleSave();

private:
    static QString path(const QString &name);
    static void loadInto(PackageModel *model, const QString &file);
    static void saveFrom(PackageModel *model, const QString &file);

    PackageModel *m_downloads;
    PackageModel *m_grabber;
    QTimer m_debounce;
    QTimer m_periodic;
};
