#pragma once

#include <QLockFile>
#include <QObject>
#include <QStringList>

#include <memory>

class QFileSystemWatcher;

// Una sola ventana de BatDownloader: si ya hay una abierta, los enlaces o
// archivos recibidos por la línea de órdenes se le envían y este proceso
// termina. Usa solo archivos (QtCore): un bloqueo y una carpeta de peticiones
// que la instancia principal vigila. (Copiado de BatCode.)
class SingleInstance : public QObject
{
    Q_OBJECT
public:
    explicit SingleInstance(QObject *parent = nullptr);

    // true si este proceso es la instancia principal (y empieza a escuchar);
    // false si ya había otra: las rutas se le han enviado y hay que salir
    // waitMs: cuánto esperar a que se libere el bloqueo (al reiniciar, la anterior aún está cerrándose)
    bool start(const QStringList &paths, int waitMs = 100);

Q_SIGNALS:
    void openRequested(const QStringList &paths);   // URLs o rutas absolutas (vacío = solo traer al frente)

private:
    void processRequests();
    QString m_dir;
    std::unique_ptr<QLockFile> m_lock;
    QFileSystemWatcher *m_watcher = nullptr;
};
