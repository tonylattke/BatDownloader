#include "DownloadManager.h"

#include "LinkUtils.h"
#include "PackageModel.h"
#include "ProcessDownloadTask.h"
#include "app/Settings.h"
#include "browser/BrowserDownloadTask.h"
#include "plugins/PluginRegistry.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QWebEngineDownloadRequest>

#include <cmath>

DownloadManager::DownloadManager(PackageModel *model, PluginRegistry *registry, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_registry(registry)
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &DownloadManager::schedule);
    m_timer.start();
}

void DownloadManager::setState(DownloadLink *link, LinkState state, const QString &status)
{
    link->state = state;
    link->status = status;
    if (state != LinkState::Downloading) {
        link->speed = 0;
        link->connections = 0;
        link->eta = -1;
    }
    m_model->linkChanged(link);
}

void DownloadManager::start()
{
    if (m_running)
        return;
    m_running = true;
    m_allFinishedEmitted = false;
    m_held.clear();
    Settings::instance()->setValue(QStringLiteral("general/wasRunning"), true);
    Q_EMIT runningChanged(true);
    schedule();
}

void DownloadManager::stop()
{
    m_running = false;
    m_forced.clear();
    const QStringList ids = m_active.keys();
    for (const QString &id : ids)
        stopActive(id, LinkState::Paused);
    // Las esperas y reintentos programados también se cancelan
    for (auto it = m_retryAt.begin(); it != m_retryAt.end(); ++it)
        if (DownloadLink *l = m_model->link(it.key()))
            setState(l, l->done > 0 ? LinkState::Paused : LinkState::Idle);
    m_retryAt.clear();
    Settings::instance()->setValue(QStringLiteral("general/wasRunning"), false);
    Q_EMIT runningChanged(false);
}

void DownloadManager::startLinks(const QList<DownloadLink *> &links)
{
    for (DownloadLink *l : links) {
        if (m_active.contains(l->id))
            continue;
        if (l->state == LinkState::Finished || l->state == LinkState::Extracted || l->state == LinkState::Extracting)
            continue;
        l->enabled = true;
        m_held.remove(l->id);
        m_retryAt.remove(l->id);
        setState(l, LinkState::Queued);
        m_forced.insert(l->id);
    }
    schedule();
}

void DownloadManager::stopLinks(const QList<DownloadLink *> &links)
{
    for (DownloadLink *l : links) {
        m_forced.remove(l->id);
        m_retryAt.remove(l->id);
        if (m_active.contains(l->id))
            stopActive(l->id, LinkState::Paused);
        else if (l->state == LinkState::Queued || l->state == LinkState::Waiting)
            setState(l, l->done > 0 ? LinkState::Paused : LinkState::Idle);
        // Detenido a mano: no vuelve a empezar solo hasta que se pida
        m_held.insert(l->id);
    }
}

void DownloadManager::resetLinks(const QList<DownloadLink *> &links)
{
    for (DownloadLink *l : links) {
        m_forced.remove(l->id);
        m_retryAt.remove(l->id);
        if (m_active.contains(l->id))
            stopActive(l->id, LinkState::Idle);
        if (l->package && !l->name.isEmpty()) {
            const QString base = QDir(l->package->folder).filePath(l->name);
            QFile::remove(base + QStringLiteral(".part"));
            QFile::remove(base + QStringLiteral(".bdpart"));
        }
        l->done = 0;
        l->retries = 0;
        l->filePath.clear();
        l->enabled = true;
        l->extra.remove(QStringLiteral("browserOnly"));
        if (l->package) {
            l->package->finishedNotified = false;
            l->package->status.clear();
        }
        setState(l, LinkState::Idle);
    }
    m_allFinishedEmitted = false;
    schedule();
}

void DownloadManager::releaseLinks(const QList<DownloadLink *> &links)
{
    for (DownloadLink *l : links) {
        m_forced.remove(l->id);
        m_retryAt.remove(l->id);
        if (m_active.contains(l->id))
            stopActive(l->id, LinkState::Paused);
    }
}

void DownloadManager::stopActive(const QString &id, LinkState newState)
{
    Active a = m_active.take(id);
    DownloadLink *link = m_model->link(id);
    bool resumable = true;
    if (a.task) {
        resumable = a.task->resumable();
        a.task->disconnect(this);
        a.task->stop();
        a.task->deleteLater();
    } else if (a.plugin) {
        a.plugin->cancel(id);
    }
    if (!link)
        return;
    if (!resumable)
        link->done = 0;
    if (newState == LinkState::Paused && link->done <= 0)
        newState = LinkState::Idle;
    setState(link, newState, newState == LinkState::Paused ? linkStateName(LinkState::Paused) : QString());
}

bool DownloadManager::isEligible(const DownloadLink *link) const
{
    if (!link->enabled || m_active.contains(link->id) || m_retryAt.contains(link->id) || m_held.contains(link->id))
        return false;
    switch (link->state) {
    case LinkState::Idle:
    case LinkState::Queued:
    case LinkState::Paused:
        return true;
    default:
        return false;
    }
}

void DownloadManager::schedule()
{
    // Esperas y reintentos vencidos
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = m_retryAt.begin(); it != m_retryAt.end();) {
        DownloadLink *l = m_model->link(it.key());
        if (!l) {
            it = m_retryAt.erase(it);
            continue;
        }
        if (it.value() <= now) {
            it = m_retryAt.erase(it);
            setState(l, LinkState::Queued);
        } else {
            const qint64 left = (it.value() - now + 999) / 1000;
            const QString reason = l->extra.value(QStringLiteral("waitReason")).toString();
            l->status = reason.isEmpty() ? tr("Esperando %1 s").arg(left) : tr("%1 (%2 s)").arg(reason).arg(left);
            m_model->linkChanged(l);
            ++it;
        }
    }

    if (!m_running && m_forced.isEmpty())
        return;

    Settings *s = Settings::instance();
    const int maxParallel = qMax(1, s->maxParallel());
    const int maxPerHost = s->perHostLimitEnabled() ? qMax(1, s->maxPerHost()) : 1000;
    int active = int(m_active.size());
    QHash<QString, int> perHost;
    QHash<QString, int> perPlugin;
    int userBusy = 0;
    for (auto it = m_active.cbegin(); it != m_active.cend(); ++it) {
        perHost[it->host]++;
        if (it->plugin)
            perPlugin[it->plugin->id()]++;
        if (it->plugin && it->plugin->needsUser() && !it->task)
            ++userBusy;
    }

    for (FilePackage *p : m_model->packages()) {
        for (DownloadLink *l : std::as_const(p->links)) {
            const bool forced = m_forced.contains(l->id);
            if (!forced && !m_running)
                continue;
            if (!forced && !isEligible(l))
                continue;
            if (forced && (m_active.contains(l->id)))
                continue;
            if (!forced && active >= maxParallel)
                return;
            if (!forced && perHost.value(l->host) >= maxPerHost)
                continue;
            Plugin *plugin = m_registry->find(QUrl(l->url), l->pluginId);
            if (!plugin) {
                m_forced.remove(l->id);
                setState(l, LinkState::Failed, tr("No hay ningún plugin para este enlace"));
                continue;
            }
            // Los captchas, de uno en uno
            if (plugin->needsUser() && userBusy >= 1 && !forced)
                continue;
            // Hosters gratis que solo dejan N descargas a la vez (1fichier: una)
            if (!forced && plugin->maxParallel() > 0 && perPlugin.value(plugin->id()) >= plugin->maxParallel())
                continue;
            perPlugin[plugin->id()]++;
            if (plugin->needsUser())
                ++userBusy;
            ++active;
            perHost[l->host]++;
            startLink(l, plugin);
        }
    }
    checkAllFinished();
}

void DownloadManager::startLink(DownloadLink *link, Plugin *plugin)
{
    m_forced.remove(link->id);
    const int token = ++m_token;
    Active a;
    a.plugin = plugin;
    a.token = token;
    a.host = link->host;
    m_active.insert(link->id, a);
    if (link->package)
        link->package->finishedNotified = false;
    setState(link, LinkState::Resolving, linkStateName(LinkState::Resolving));

    LinkRequest request;
    request.id = link->id;
    request.url = QUrl(link->url);
    request.name = link->name;
    request.folder = link->package ? link->package->folder : Settings::instance()->downloadFolder();
    request.packageName = link->package ? link->package->name : QString();
    request.extra = link->extra;
    const QString id = link->id;
    plugin->resolve(
        request,
        [this, id, token](LinkState state, const QString &text) {
            auto it = m_active.constFind(id);
            DownloadLink *l = m_model->link(id);
            if (it == m_active.constEnd() || it->token != token || !l)
                return;
            setState(l, state, text);
            if (state == LinkState::WaitingUser)
                Q_EMIT userNeeded(tr("«%1» necesita tu ayuda en la pestaña Navegador").arg(l->name));
        },
        [this, id, token](const ResolveResult &result) { onResolved(id, token, result); });
}

void DownloadManager::onResolved(const QString &id, int token, const ResolveResult &r)
{
    auto it = m_active.find(id);
    DownloadLink *link = m_model->link(id);
    if (it == m_active.end() || it->token != token || !link) {
        // Resolución abandonada: si el navegador ya empezó la descarga, se cancela
        if (r.kind == ResolveResult::Browser && r.browserDownload)
            if (auto *d = qobject_cast<QWebEngineDownloadRequest *>(r.browserDownload.data()))
                d->cancel();
        return;
    }
    Settings *s = Settings::instance();
    const QString folder = link->package ? link->package->folder : s->downloadFolder();
    switch (r.kind) {
    case ResolveResult::Error:
        m_active.erase(it);
        failLink(link, r.error, r.retryable);
        break;
    case ResolveResult::Offline:
        m_active.erase(it);
        link->availability = Availability::Offline;
        setState(link, LinkState::Offline, r.error.isEmpty() ? linkStateName(LinkState::Offline) : r.error);
        checkPackage(link->package);
        break;
    case ResolveResult::Wait:
        m_active.erase(it);
        link->extra.insert(QStringLiteral("waitReason"), tr("El servidor pide esperar"));
        m_retryAt.insert(id, QDateTime::currentMSecsSinceEpoch() + qint64(qMax(1, r.waitSeconds)) * 1000);
        setState(link, LinkState::Waiting, tr("Esperando %1 s").arg(r.waitSeconds));
        break;
    case ResolveResult::Http: {
        HttpJob job;
        job.url = r.url;
        job.headers = r.headers;
        job.folder = folder;
        // Con algo descargado se mantiene el nombre para encontrar el .part
        job.fileName = link->done > 0 || r.fileName.isEmpty() ? link->name : r.fileName;
        job.maxChunks = r.maxChunks > 0 ? r.maxChunks : s->maxChunks();
        job.rejectHtml = r.rejectHtml;
        job.postProcess = r.postProcess;
        job.postProcessLabel = r.postProcessLabel;
        switch (s->fileExists()) {
        case 1: job.existsPolicy = FileExistsAction::Overwrite; break;
        case 2: job.existsPolicy = FileExistsAction::Skip; break;
        case 3: job.existsPolicy = FileExistsAction::Rename; break;
        default: job.existsPolicy = FileExistsAction::Ask; break;
        }
        job.askExists = m_existsHandler;
        Plugin *plugin = it->plugin;
        attachTask(link, new HttpDownloadTask(job, this), plugin && plugin->needsUser());
        break;
    }
    case ResolveResult::Process:
        attachTask(link, new ProcessDownloadTask(r.program, r.arguments, folder, this), false);
        break;
    case ResolveResult::Browser: {
        auto *download = qobject_cast<QWebEngineDownloadRequest *>(r.browserDownload.data());
        if (!download) {
            m_active.erase(it);
            failLink(link, tr("La descarga del navegador se perdió"), true);
            break;
        }
        attachTask(link, new BrowserDownloadTask(download, this), false);
        break;
    }
    }
    schedule();
}

void DownloadManager::attachTask(DownloadLink *link, DownloadTask *task, bool fromBrowserHandOff)
{
    const QString id = link->id;
    m_active[id].task = task;
    setState(link, LinkState::Downloading, QString());
    connect(task, &DownloadTask::progress, this, [this, id](qint64 done, qint64 total, double speed, int connections) {
        DownloadLink *l = m_model->link(id);
        if (!l)
            return;
        l->state = LinkState::Downloading;
        l->done = done;
        if (total > 0)
            l->size = total;
        l->speed = speed;
        l->connections = connections;
        l->eta = speed > 0 && l->size > 0 ? qint64((l->size - done) / speed) : -1;
        m_model->linkChanged(l);
    });
    connect(task, &DownloadTask::nameResolved, this, [this, id](const QString &name) {
        if (DownloadLink *l = m_model->link(id)) {
            if (!name.isEmpty())
                l->name = name;
            m_model->linkChanged(l);
        }
    });
    connect(task, &DownloadTask::statusText, this, [this, id](const QString &text) {
        if (DownloadLink *l = m_model->link(id)) {
            l->status = text;
            m_model->linkChanged(l);
        }
    });
    connect(task, &DownloadTask::finished, this, [this, id](const QString &path) { onTaskFinished(id, path, false); });
    connect(task, &DownloadTask::skipped, this, [this, id](const QString &path) { onTaskFinished(id, path, true); });
    connect(task, &DownloadTask::failed, this, [this, id, fromBrowserHandOff](const QString &error, bool retryable) {
        onTaskFailed(id, error, retryable, fromBrowserHandOff);
    });
    task->start();
}

void DownloadManager::onTaskFinished(const QString &id, const QString &path, bool skipped)
{
    Active a = m_active.take(id);
    if (a.task)
        a.task->deleteLater();
    DownloadLink *link = m_model->link(id);
    if (!link)
        return;
    link->filePath = path;
    if (!path.isEmpty())
        link->name = QFileInfo(path).fileName();
    const qint64 size = QFileInfo(path).size();
    if (size > 0 || link->size < 0)
        link->size = size;
    link->done = link->size;
    link->retries = 0;
    link->extra.remove(QStringLiteral("waitReason"));
    setState(link, skipped ? LinkState::Skipped : LinkState::Finished, linkStateName(skipped ? LinkState::Skipped : LinkState::Finished));
    if (!skipped)
        Q_EMIT linkFinished(link->name, path, link->size);
    FilePackage *package = link->package;
    if (!skipped && Settings::instance()->removeFinished() == 1 && !LinkUtils::isArchiveFile(link->name)
        && !link->name.endsWith(QStringLiteral(".sfv"), Qt::CaseInsensitive)) {
        const bool lastOne = package && package->links.size() == 1;
        if (!lastOne) {
            m_model->removeLinks({link});
            package = nullptr;
        }
    }
    if (package)
        checkPackage(package);
    schedule();
}

void DownloadManager::onTaskFailed(const QString &id, const QString &error, bool retryable, bool fromBrowserHandOff)
{
    Active a = m_active.take(id);
    if (a.task)
        a.task->deleteLater();
    DownloadLink *link = m_model->link(id);
    if (!link)
        return;
    // El motor propio no pudo repetir la descarga que capturó el navegador:
    // la próxima vez se deja terminar al propio navegador
    if (fromBrowserHandOff && !link->extra.value(QStringLiteral("browserOnly")).toBool() && link->done <= 0) {
        link->extra.insert(QStringLiteral("browserOnly"), true);
        setState(link, LinkState::Queued, tr("Reintentando desde el navegador integrado: %1").arg(error));
        m_forced.insert(id);
        schedule();
        return;
    }
    failLink(link, error, retryable);
    schedule();
}

void DownloadManager::failLink(DownloadLink *link, const QString &error, bool retryable)
{
    Settings *s = Settings::instance();
    if (retryable && link->retries < s->maxRetries()) {
        ++link->retries;
        const int delay = qMin(300, int(5 * std::pow(3.0, link->retries - 1)));
        link->extra.insert(QStringLiteral("waitReason"), tr("Reintento %1/%2: %3").arg(link->retries).arg(s->maxRetries()).arg(error));
        m_retryAt.insert(link->id, QDateTime::currentMSecsSinceEpoch() + qint64(delay) * 1000);
        setState(link, LinkState::Waiting, link->extra.value(QStringLiteral("waitReason")).toString());
        return;
    }
    if (!link->mirrors.isEmpty()) {
        // Otro hoster con el mismo archivo
        const QString next = link->mirrors.takeFirst();
        link->url = next;
        link->host = LinkUtils::hostOf(QUrl(next));
        link->pluginId.clear();
        if (Plugin *p = m_registry->find(QUrl(next)))
            link->pluginId = p->id() == QStringLiteral("direct") ? QString() : p->id();
        link->extra.remove(QStringLiteral("headers"));
        link->extra.remove(QStringLiteral("browserOnly"));
        link->retries = 0;
        setState(link, LinkState::Queued, tr("Probando otro mirror (%1): %2").arg(link->host, error));
        return;
    }
    link->extra.remove(QStringLiteral("waitReason"));
    setState(link, LinkState::Failed, error);
    Q_EMIT notify(tr("Error de descarga"), QStringLiteral("%1: %2").arg(link->name, error));
    checkAllFinished();
}

void DownloadManager::checkPackage(FilePackage *package)
{
    if (!package || package->finishedNotified || !package->isFinished())
        return;
    package->finishedNotified = true;
    m_model->packageChanged(package);
    Q_EMIT packageFinished(package);
}

void DownloadManager::checkAllFinished()
{
    if (!m_running || m_allFinishedEmitted || !m_active.isEmpty() || !m_retryAt.isEmpty() || !m_forced.isEmpty())
        return;
    for (FilePackage *p : m_model->packages())
        for (DownloadLink *l : std::as_const(p->links))
            if (isEligible(l))
                return;
    m_allFinishedEmitted = true;
    Q_EMIT allFinished();
}
