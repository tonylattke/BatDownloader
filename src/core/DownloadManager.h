#pragma once

#include "DownloadLink.h"
#include "HttpDownloadTask.h"
#include "plugins/Plugin.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <functional>

class PackageModel;
class PluginRegistry;
class DownloadTask;

// Planificador de la lista de descargas: decide qué enlaces empiezan
// (máximo en paralelo, máximo por servidor, uno a la vez si necesita al
// usuario), pide la URL directa al plugin, lanza la descarga y gestiona los
// reintentos con espera creciente y el cambio de mirror.
class DownloadManager : public QObject
{
    Q_OBJECT
public:
    DownloadManager(PackageModel *model, PluginRegistry *registry, QObject *parent = nullptr);

    bool isRunning() const { return m_running; }
    void start();
    void stop();

    void startLinks(const QList<DownloadLink *> &links);  // ahora, aunque se supere el máximo
    void stopLinks(const QList<DownloadLink *> &links);
    void resetLinks(const QList<DownloadLink *> &links);  // borra lo descargado y vuelve a empezar
    void releaseLinks(const QList<DownloadLink *> &links); // antes de quitarlos de la lista

    void setFileExistsHandler(std::function<FileExistsAction(const QString &)> handler) { m_existsHandler = std::move(handler); }

    int activeCount() const { return int(m_active.size()); }
    bool isActive(const QString &linkId) const { return m_active.contains(linkId); }

Q_SIGNALS:
    void runningChanged(bool running);
    void packageFinished(FilePackage *package);
    void linkFinished(const QString &name, const QString &path, qint64 size);
    void allFinished();
    void notify(const QString &title, const QString &message);
    void userNeeded(const QString &message);

private:
    struct Active {
        QPointer<DownloadTask> task;
        Plugin *plugin = nullptr;
        int token = 0;
        QString host;
    };

    void schedule();
    void startLink(DownloadLink *link, Plugin *plugin);
    void onResolved(const QString &id, int token, const ResolveResult &result);
    void attachTask(DownloadLink *link, DownloadTask *task, bool fromBrowserHandOff);
    void onTaskFinished(const QString &id, const QString &path, bool skipped);
    void onTaskFailed(const QString &id, const QString &error, bool retryable, bool fromBrowserHandOff);
    void failLink(DownloadLink *link, const QString &error, bool retryable);
    void stopActive(const QString &id, LinkState newState);
    void checkPackage(FilePackage *package);
    void checkAllFinished();
    bool isEligible(const DownloadLink *link) const;
    void setState(DownloadLink *link, LinkState state, const QString &status = {});

    PackageModel *m_model;
    PluginRegistry *m_registry;
    QHash<QString, Active> m_active;
    QHash<QString, qint64> m_retryAt;
    QSet<QString> m_forced;
    QSet<QString> m_held;   // detenidos a mano: no se reanudan solos
    QTimer m_timer;
    bool m_running = false;
    bool m_allFinishedEmitted = true;
    int m_token = 0;
    std::function<FileExistsAction(const QString &)> m_existsHandler;
};
