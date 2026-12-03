#pragma once

#include <QWidget>

class PackageModel;
class QGridLayout;
class QLabel;

// Panel inferior "Información general": paquetes, enlaces, bytes, velocidad...
class InfoPanel : public QWidget
{
    Q_OBJECT
public:
    enum Mode { Downloads, Grabber };
    InfoPanel(PackageModel *model, Mode mode, QWidget *parent = nullptr);
    void refresh();

private:
    QLabel *addField(QGridLayout *grid, int row, int column, const QString &title);
    PackageModel *m_model;
    Mode m_mode;
    QLabel *m_packages;
    QLabel *m_links;
    QLabel *m_total;
    QLabel *m_done;
    QLabel *m_speed;
    QLabel *m_remaining;
    QLabel *m_connections;
    QLabel *m_running;
};
