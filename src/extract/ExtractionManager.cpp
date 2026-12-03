#include "ExtractionManager.h"

#include "ToolManager.h"
#include "app/Settings.h"
#include "core/Crc32.h"
#include "core/LinkUtils.h"
#include "core/PackageModel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QTemporaryFile>
#include <QThread>

#include <algorithm>

namespace {
const QString kNoPassword = QStringLiteral("BatDownloaderSinClave");

bool isWrongPassword(const QString &output)
{
    return output.contains(QStringLiteral("Wrong password"), Qt::CaseInsensitive)
           || output.contains(QStringLiteral("Can not open encrypted archive"), Qt::CaseInsensitive)
           || output.contains(QStringLiteral("Data Error in encrypted file"), Qt::CaseInsensitive);
}

QString lastErrorLine(const QString &output)
{
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const QString l = it->trimmed();
        if (l.startsWith(QStringLiteral("ERROR")) || l.contains(QStringLiteral("Error"), Qt::CaseInsensitive))
            return l;
    }
    return lines.isEmpty() ? QString() : lines.last().trimmed();
}
} // namespace

ExtractionManager::ExtractionManager(PackageModel *model, QObject *parent)
    : QObject(parent)
    , m_model(model)
{
}

FilePackage *ExtractionManager::currentPackage() const
{
    return m_model->package(m_current);
}

void ExtractionManager::processPackage(FilePackage *package, bool force)
{
    if (!package || m_current == package->id || m_queue.contains(package->id))
        return;
    m_queue << package->id;
    m_forced.insert(package->id, force);
    if (m_current.isEmpty())
        next();
}

void ExtractionManager::next()
{
    m_current.clear();
    while (!m_queue.isEmpty()) {
        const QString id = m_queue.takeFirst();
        const bool forced = m_forced.take(id);
        if (!m_model->package(id))
            continue;
        m_current = id;
        m_currentForced = forced;
        m_allOk = true;
        m_messages.clear();
        startCrc();
        return;
    }
}

// --- 1. SFV/CRC -------------------------------------------------------------

void ExtractionManager::startCrc()
{
    FilePackage *p = currentPackage();
    if (!p) {
        next();
        return;
    }
    QString sfvPath;
    for (const DownloadLink *l : std::as_const(p->links))
        if (l->name.endsWith(QStringLiteral(".sfv"), Qt::CaseInsensitive) && QFile::exists(l->filePath))
            sfvPath = l->filePath;
    if (!Settings::instance()->checkCrc() || sfvPath.isEmpty() || m_currentForced) {
        startExtraction();
        return;
    }
    QFile sfv(sfvPath);
    if (!sfv.open(QIODevice::ReadOnly)) {
        startExtraction();
        return;
    }
    const QHash<QString, quint32> expected = Crc32::parseSfv(sfv.readAll());
    // nombre en el .sfv -> ruta y CRC esperado
    QList<QPair<QString, quint32>> files;
    QHash<QString, QString> linkByPath;
    for (const DownloadLink *l : std::as_const(p->links)) {
        for (auto it = expected.begin(); it != expected.end(); ++it) {
            if (it.key().compare(l->name, Qt::CaseInsensitive) == 0 && QFile::exists(l->filePath)) {
                files.append({l->filePath, it.value()});
                linkByPath.insert(l->filePath, l->id);
            }
        }
    }
    if (files.isEmpty()) {
        startExtraction();
        return;
    }
    p->status = tr("Comprobando CRC...");
    m_model->packageChanged(p);
    auto results = QSharedPointer<QHash<QString, bool>>::create();
    QThread *thread = QThread::create([files, results] {
        for (const auto &f : files)
            results->insert(f.first, Crc32::ofFile(f.first) == qint64(f.second));
    });
    connect(thread, &QThread::finished, this, [this, thread, results, linkByPath] {
        thread->deleteLater();
        FilePackage *pkg = currentPackage();
        if (!pkg) {
            next();
            return;
        }
        QList<DownloadLink *> bad;
        for (auto it = results->begin(); it != results->end(); ++it) {
            DownloadLink *l = m_model->link(linkByPath.value(it.key()));
            if (!l)
                continue;
            l->status = it.value() ? tr("CRC correcto") : tr("CRC incorrecto");
            if (!it.value())
                bad << l;
            m_model->linkChanged(l);
        }
        if (!bad.isEmpty()) {
            pkg->status = tr("CRC incorrecto en %1 archivo(s)").arg(bad.size());
            m_model->packageChanged(pkg);
            Q_EMIT notify(tr("Error de CRC"), tr("%1: %2 archivo(s) dañados").arg(pkg->name).arg(bad.size()));
            Q_EMIT crcFailed(bad);
            Q_EMIT packageProcessed(pkg, false);
            next();
            return;
        }
        pkg->status.clear();
        m_model->packageChanged(pkg);
        startExtraction();
    });
    thread->start();
}

// --- 2. Extracción ------------------------------------------------------------

QStringList ExtractionManager::passwordCandidates() const
{
    QStringList out;
    if (FilePackage *p = currentPackage())
        if (!p->password.isEmpty())
            out << p->password;
    for (const QString &pw : LinkUtils::nonEmptyLines(Settings::instance()->passwords()))
        if (!out.contains(pw))
            out << pw;
    return out;
}

QString ExtractionManager::destinationFor(const Archive &archive) const
{
    FilePackage *p = currentPackage();
    Settings *s = Settings::instance();
    QString dest = p ? p->folder : s->downloadFolder();
    if (s->extractToOtherFolder() && !s->extractFolder().trimmed().isEmpty()) {
        dest = s->extractFolder().trimmed();
        const QString name = p ? LinkUtils::sanitizeFileName(p->name) : QString();
        dest.replace(QStringLiteral("<jd:packagename>"), name, Qt::CaseInsensitive);
        dest.replace(QStringLiteral("%PACKAGENAME%"), name, Qt::CaseInsensitive);
    }
    if (s->extractSubfolder())
        dest += QLatin1Char('/') + LinkUtils::sanitizeFileName(archive.baseName);
    return QDir::cleanPath(QDir::fromNativeSeparators(dest));
}

void ExtractionManager::startExtraction()
{
    FilePackage *p = currentPackage();
    Settings *s = Settings::instance();
    if (!p || (!m_currentForced && (!s->extractEnabled() || !s->autoExtract() || !p->extract))) {
        if (p)
            Q_EMIT packageProcessed(p, true);
        next();
        return;
    }
    QStringList paths;
    for (const DownloadLink *l : std::as_const(p->links)) {
        const bool done = l->state == LinkState::Finished || l->state == LinkState::Skipped || l->state == LinkState::Extracted
                          || l->state == LinkState::ExtractFailed;
        if (done && !l->filePath.isEmpty() && QFile::exists(l->filePath))
            paths << l->filePath;
    }
    m_archives.clear();
    for (const LinkUtils::ArchiveSet &set : LinkUtils::findArchives(paths))
        m_archives.append({set.first, set.volumes, set.baseName});
    if (m_archives.isEmpty()) {
        Q_EMIT packageProcessed(p, true);
        next();
        return;
    }
    m_sevenZip = ToolManager::instance()->path(ToolManager::SevenZip);
    if (m_sevenZip.isEmpty()) {
        p->status = tr("Error de extracción: falta 7-Zip (Opciones › Herramientas externas)");
        m_model->packageChanged(p);
        Q_EMIT notify(tr("Extracción"), p->status);
        Q_EMIT packageProcessed(p, false);
        next();
        return;
    }
    extractNext();
}

void ExtractionManager::extractNext()
{
    if (m_archives.isEmpty()) {
        finishPackage();
        return;
    }
    m_archive = m_archives.takeFirst();
    m_entries.clear();
    setArchiveStatus(int(LinkState::Extracting), tr("Abriendo %1...").arg(QFileInfo(m_archive.first).fileName()));
    listArchive({}, -1);
}

void ExtractionManager::setArchiveStatus(int state, const QString &text)
{
    FilePackage *p = currentPackage();
    if (!p)
        return;
    for (DownloadLink *l : std::as_const(p->links)) {
        if (!m_archive.volumes.contains(l->filePath))
            continue;
        l->state = LinkState(state);
        l->status = text;
        m_model->linkChanged(l);
    }
    p->status = text;
    m_model->packageChanged(p);
}

void ExtractionManager::run7z(const QStringList &args, std::function<void(int, const QString &)> done,
                              std::function<void(const QString &)> onLine)
{
    auto *process = new QProcess(this);
    m_process = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    auto buffer = QSharedPointer<QByteArray>::create();
    auto all = QSharedPointer<QString>::create();
    connect(process, &QProcess::readyRead, this, [process, buffer, all, onLine] {
        const QByteArray chunk = process->readAll();
        *all += QString::fromUtf8(chunk);
        if (!onLine)
            return;
        *buffer += chunk;
        // 7-Zip reescribe el porcentaje con retrocesos (\b) en la misma línea
        buffer->replace('\b', '\n');
        buffer->replace('\r', '\n');
        int idx;
        while ((idx = buffer->indexOf('\n')) >= 0) {
            const QString line = QString::fromUtf8(buffer->left(idx)).trimmed();
            buffer->remove(0, idx + 1);
            if (!line.isEmpty())
                onLine(line);
        }
    });
    connect(process, &QProcess::finished, this, [process, all, done](int code, QProcess::ExitStatus status) {
        *all += QString::fromUtf8(process->readAll());
        process->deleteLater();
        done(status == QProcess::NormalExit ? code : -1, *all);
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        process->deleteLater();
        done(-1, tr("No se pudo ejecutar 7-Zip"));
    });
    process->start(m_sevenZip, args);
    process->closeWriteChannel();
}

QList<ExtractionManager::Entry> ExtractionManager::parseListing(const QString &output)
{
    QList<Entry> entries;
    const int start = output.indexOf(QStringLiteral("\n----------"));
    if (start < 0)
        return entries;
    Entry current;
    bool has = false;
    for (const QString &raw : output.mid(start + 11).split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) {
            if (has && !current.path.isEmpty())
                entries << current;
            current = Entry{};
            has = false;
            continue;
        }
        const int eq = line.indexOf(QStringLiteral(" = "));
        if (eq < 0)
            continue;
        const QString key = line.left(eq);
        const QString value = line.mid(eq + 3);
        has = true;
        if (key == QStringLiteral("Path"))
            current.path = QDir::fromNativeSeparators(value);
        else if (key == QStringLiteral("Size"))
            current.size = value.toLongLong();
        else if (key == QStringLiteral("Encrypted"))
            current.encrypted = value == QStringLiteral("+");
        else if (key == QStringLiteral("Folder"))
            current.folder = value == QStringLiteral("+");
        else if (key == QStringLiteral("Attributes") && value.startsWith(QLatin1Char('D')))
            current.folder = true;
    }
    if (has && !current.path.isEmpty())
        entries << current;
    return entries;
}

// index = -1: sin contraseña; después, cada candidata
void ExtractionManager::listArchive(const QStringList &passwords, int index)
{
    const QStringList candidates = index < 0 ? passwordCandidates() : passwords;
    const QString pw = index < 0 ? kNoPassword : candidates.value(index);
    run7z({QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-sccUTF-8"), QStringLiteral("-p") + pw, m_archive.first},
          [this, candidates, index, pw](int code, const QString &output) {
              if (code == 0) {
                  m_entries = parseListing(output);
                  if (index >= 0) {
                      // Cabeceras cifradas: la contraseña ya está comprobada
                      runExtract(pw);
                      return;
                  }
                  QString smallest;
                  qint64 smallestSize = -1;
                  for (const Entry &e : std::as_const(m_entries)) {
                      if (e.encrypted && !e.folder && (smallestSize < 0 || e.size < smallestSize)) {
                          smallest = e.path;
                          smallestSize = e.size;
                      }
                  }
                  if (smallest.isEmpty())
                      runExtract(QString());
                  else
                      testPassword(candidates, 0, smallest);
                  return;
              }
              if (isWrongPassword(output)) {
                  const int nextIndex = index + 1;
                  if (nextIndex >= candidates.size()) {
                      finishArchive(false, tr("contraseña desconocida"));
                      return;
                  }
                  setArchiveStatus(int(LinkState::Extracting), tr("Probando contraseñas (%1/%2)...").arg(nextIndex + 1).arg(candidates.size()));
                  listArchive(candidates, nextIndex);
                  return;
              }
              finishArchive(false, lastErrorLine(output));
          });
}

void ExtractionManager::testPassword(const QStringList &passwords, int index, const QString &smallest)
{
    if (index >= passwords.size()) {
        finishArchive(false, tr("contraseña desconocida"));
        return;
    }
    setArchiveStatus(int(LinkState::Extracting), tr("Probando contraseñas (%1/%2)...").arg(index + 1).arg(passwords.size()));
    const QString pw = passwords.at(index);
    run7z({QStringLiteral("t"), QStringLiteral("-sccUTF-8"), QStringLiteral("-p") + pw, m_archive.first, QStringLiteral("-r-"),
           QStringLiteral("--"), QDir::toNativeSeparators(smallest)},
          [this, passwords, index, smallest, pw](int code, const QString &output) {
              if (code == 0) {
                  runExtract(pw);
                  return;
              }
              if (isWrongPassword(output) || code == 2) {
                  testPassword(passwords, index + 1, smallest);
                  return;
              }
              finishArchive(false, lastErrorLine(output));
          });
}

void ExtractionManager::runExtract(const QString &password)
{
    FilePackage *p = currentPackage();
    if (!p) {
        next();
        return;
    }
    if (!password.isEmpty() && p->password.isEmpty()) {
        p->password = password; // se recuerda para los demás volúmenes/archivos del paquete
        Q_EMIT m_model->structureChanged();
    }
    const QString dest = destinationFor(m_archive);
    QDir().mkpath(dest);
    QStringList args{QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-bsp1"), QStringLiteral("-bb0"),
                     QStringLiteral("-sccUTF-8"), QStringLiteral("-p") + (password.isEmpty() ? kNoPassword : password),
                     QStringLiteral("-o") + QDir::toNativeSeparators(dest)};
    switch (Settings::instance()->extractIfExists()) {
    case 1: args << QStringLiteral("-aos"); break;
    case 2: args << QStringLiteral("-aou"); break;
    default: args << QStringLiteral("-aoa"); break;
    }
    // Archivos excluidos por las expresiones regulares de Opciones
    QList<QRegularExpression> excludes;
    for (const QString &line : LinkUtils::regexLines(Settings::instance()->extractExclude())) {
        QRegularExpression re(QStringLiteral("^(?:%1)$").arg(line), QRegularExpression::CaseInsensitiveOption);
        if (re.isValid())
            excludes << re;
    }
    auto listFile = QSharedPointer<QTemporaryFile>::create();
    if (!excludes.isEmpty()) {
        QStringList excluded;
        for (const Entry &e : std::as_const(m_entries)) {
            for (const QRegularExpression &re : std::as_const(excludes)) {
                if (re.match(e.path).hasMatch() || re.match(QFileInfo(e.path).fileName()).hasMatch()) {
                    excluded << QDir::toNativeSeparators(e.path);
                    break;
                }
            }
        }
        if (!excluded.isEmpty() && listFile->open()) {
            listFile->write(excluded.join(QLatin1Char('\n')).toUtf8());
            listFile->flush();
            args << QStringLiteral("-scsUTF-8") << QStringLiteral("-x@") + QDir::toNativeSeparators(listFile->fileName());
        }
    }
    args << QStringLiteral("--") << m_archive.first;
    const QString name = QFileInfo(m_archive.first).fileName();
    setArchiveStatus(int(LinkState::Extracting), tr("Extrayendo %1...").arg(name));
    static const QRegularExpression percent(QStringLiteral(R"(^(\d{1,3})%)"));
    int *last = new int(-1);
    run7z(
        args,
        [this, listFile, last](int code, const QString &output) {
            delete last;
            Q_UNUSED(listFile) // vive hasta que termina 7-Zip
            if (code == 0 || code == 1)
                finishArchive(true, {});
            else
                finishArchive(false, isWrongPassword(output) ? tr("contraseña incorrecta") : lastErrorLine(output));
        },
        [this, name, last](const QString &line) {
            const auto m = percent.match(line);
            if (!m.hasMatch())
                return;
            const int value = m.captured(1).toInt();
            if (value == *last)
                return;
            *last = value;
            setArchiveStatus(int(LinkState::Extracting), tr("Extrayendo %1: %2%").arg(name).arg(value));
        });
}

void ExtractionManager::finishArchive(bool ok, const QString &message)
{
    const QString name = QFileInfo(m_archive.first).fileName();
    if (ok) {
        setArchiveStatus(int(LinkState::Extracted), tr("Extracción correcta: %1").arg(name));
        const int policy = Settings::instance()->deleteArchives();
        if (policy > 0) {
            for (const QString &vol : std::as_const(m_archive.volumes)) {
                if (policy == 1)
                    QFile::moveToTrash(vol);
                else
                    QFile::remove(vol);
            }
        }
        if (Settings::instance()->deleteArchiveLinks()) {
            if (FilePackage *p = currentPackage()) {
                QList<DownloadLink *> remove;
                for (DownloadLink *l : std::as_const(p->links))
                    if (m_archive.volumes.contains(l->filePath))
                        remove << l;
                // Si el paquete se queda vacío desaparece: se procesa antes de borrar
                if (remove.size() < p->links.size())
                    m_model->removeLinks(remove);
            }
        }
    } else {
        m_allOk = false;
        const QString text = tr("Error de extracción: %1 (%2)").arg(name, message);
        setArchiveStatus(int(LinkState::ExtractFailed), text);
        m_messages << text;
    }
    extractNext();
}

void ExtractionManager::finishPackage()
{
    FilePackage *p = currentPackage();
    if (p) {
        if (m_allOk) {
            p->status = tr("Extracción correcta");
            Q_EMIT notify(tr("Extracción terminada"), p->name);
        } else {
            p->status = m_messages.value(0);
            Q_EMIT notify(tr("Error de extracción"), QStringLiteral("%1\n%2").arg(p->name, m_messages.join(QLatin1Char('\n'))));
        }
        m_model->packageChanged(p);
        Q_EMIT m_model->structureChanged();
        Q_EMIT packageProcessed(p, m_allOk);
    }
    next();
}
