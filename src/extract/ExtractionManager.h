#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <functional>

class PackageModel;
struct FilePackage;
struct DownloadLink;
class QProcess;

// Postproceso de un paquete terminado, de uno en uno:
//  1. Comprobación SFV/CRC32 si el paquete trae un .sfv
//  2. Extracción con 7-Zip de cada archivo comprimido (rar multiparte, 7z.001...):
//     prueba la contraseña del paquete y la lista de contraseñas de Opciones,
//     respeta las expresiones de exclusión y la política "si el archivo existe",
//     y borra los comprimidos al terminar si así se configuró.
class ExtractionManager : public QObject
{
    Q_OBJECT
public:
    explicit ExtractionManager(PackageModel *model, QObject *parent = nullptr);

    // force = extraer aunque esté desactivada la extracción automática
    void processPackage(FilePackage *package, bool force = false);
    bool isBusy() const { return !m_current.isEmpty(); }

Q_SIGNALS:
    void packageProcessed(FilePackage *package, bool ok);
    void crcFailed(const QList<DownloadLink *> &links);
    void notify(const QString &title, const QString &message);

private:
    struct Archive {
        QString first;
        QStringList volumes;
        QString baseName;
    };
    struct Entry {
        QString path;
        qint64 size = 0;
        bool encrypted = false;
        bool folder = false;
    };

    void next();
    void startCrc();
    void startExtraction();
    void extractNext();
    void listArchive(const QStringList &passwords, int index);
    void testPassword(const QStringList &passwords, int index, const QString &smallest);
    void runExtract(const QString &password);
    void finishArchive(bool ok, const QString &message);
    void finishPackage();

    void run7z(const QStringList &args, std::function<void(int code, const QString &output)> done,
               std::function<void(const QString &line)> onLine = {});
    static QList<Entry> parseListing(const QString &output);
    void setArchiveStatus(int state, const QString &text);
    FilePackage *currentPackage() const;
    QStringList passwordCandidates() const;
    QString destinationFor(const Archive &archive) const;

    PackageModel *m_model;
    QStringList m_queue;      // ids de paquete
    QHash<QString, bool> m_forced;
    QString m_current;        // paquete en proceso
    bool m_currentForced = false;
    QList<Archive> m_archives;
    Archive m_archive;
    QList<Entry> m_entries;
    QString m_sevenZip;
    bool m_allOk = true;
    QStringList m_messages;
    QPointer<QProcess> m_process;
};
