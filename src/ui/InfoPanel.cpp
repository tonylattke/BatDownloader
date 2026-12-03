#include "InfoPanel.h"

#include "core/LinkUtils.h"
#include "core/PackageModel.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

InfoPanel::InfoPanel(PackageModel *model, Mode mode, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
    , m_mode(mode)
{
    setObjectName(QStringLiteral("infoPanel"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 4, 8, 4);
    auto *title = new QLabel(mode == Downloads ? tr("Información general de las descargas") : tr("Información general"), this);
    title->setObjectName(QStringLiteral("sectionHeader"));
    outer->addWidget(title);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(2);
    outer->addLayout(grid);

    m_packages = addField(grid, 0, 0, tr("Paquete(s):"));
    m_links = addField(grid, 1, 0, tr("Enlace(s):"));
    m_total = addField(grid, 0, 1, tr("Bytes totales:"));
    if (mode == Downloads) {
        m_speed = addField(grid, 1, 1, tr("Velocidad de descarga:"));
        m_done = addField(grid, 0, 2, tr("Bytes descargados:"));
        m_remaining = addField(grid, 1, 2, tr("Bytes restantes:"));
        m_connections = addField(grid, 0, 3, tr("Conexiones abiertas:"));
        m_running = addField(grid, 1, 3, tr("Descargas en curso:"));
    } else {
        m_done = addField(grid, 1, 1, tr("En línea:"));
        m_remaining = addField(grid, 0, 2, tr("Fuera de línea:"));
        m_speed = addField(grid, 1, 2, tr("Estado desconocido:"));
        m_connections = addField(grid, 0, 3, tr("Servidor(es):"));
        m_running = addField(grid, 1, 3, tr("Necesitan navegador:"));
    }
    grid->setColumnStretch(4, 1);

    auto *timer = new QTimer(this);
    timer->setInterval(1000);
    connect(timer, &QTimer::timeout, this, &InfoPanel::refresh);
    timer->start();
    refresh();
}

QLabel *InfoPanel::addField(QGridLayout *grid, int row, int column, const QString &title)
{
    auto *box = new QWidget(this);
    auto *h = new QHBoxLayout(box);
    h->setContentsMargins(0, 0, 0, 0);
    auto *t = new QLabel(title, box);
    t->setStyleSheet(QStringLiteral("color:#6c7382;"));
    auto *v = new QLabel(box);
    h->addWidget(t);
    h->addWidget(v);
    h->addStretch(1);
    grid->addWidget(box, row, column);
    return v;
}

void InfoPanel::refresh()
{
    if (!isVisible())
        return;
    int links = 0;
    qint64 total = 0, done = 0;
    bool unknownSize = false;
    double speed = 0;
    int connections = 0, running = 0, online = 0, offline = 0, unknown = 0, browser = 0;
    QSet<QString> hosts;
    for (const FilePackage *p : m_model->packages()) {
        for (const DownloadLink *l : p->links) {
            ++links;
            if (l->size >= 0)
                total += l->size;
            else
                unknownSize = true;
            done += l->done;
            speed += l->speed;
            connections += l->connections;
            if (l->state == LinkState::Downloading)
                ++running;
            hosts.insert(l->host);
            switch (l->availability) {
            case Availability::Online: ++online; break;
            case Availability::Offline: ++offline; break;
            case Availability::NeedsBrowser: ++browser; break;
            default: ++unknown; break;
            }
        }
    }
    m_packages->setText(QString::number(m_model->packages().size()));
    m_links->setText(QString::number(links));
    m_total->setText(LinkUtils::formatBytes(total) + (unknownSize ? QStringLiteral(" +") : QString()));
    if (m_mode == Downloads) {
        m_speed->setText(speed > 0 ? LinkUtils::formatSpeed(speed) : QStringLiteral("0 B/s"));
        m_done->setText(LinkUtils::formatBytes(done));
        m_remaining->setText(unknownSize ? tr("Desconocido") : LinkUtils::formatBytes(qMax<qint64>(0, total - done)));
        m_connections->setText(QString::number(connections));
        m_running->setText(QString::number(running));
    } else {
        m_done->setText(QString::number(online));
        m_remaining->setText(QString::number(offline));
        m_speed->setText(QString::number(unknown));
        m_connections->setText(QString::number(hosts.size()));
        m_running->setText(QString::number(browser));
    }
}
