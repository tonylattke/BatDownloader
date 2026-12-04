#pragma once

#include <QObject>

class QWidget;
struct ITaskbarList3;

// Barra de progreso en el botón de la barra de tareas de Windows (ITaskbarList3).
// En otros sistemas no hace nada.
class TaskbarProgress : public QObject
{
    Q_OBJECT
public:
    enum State { Hidden, Normal, Indeterminate, Paused, Error };

    explicit TaskbarProgress(QWidget *window);
    ~TaskbarProgress() override;

    // value en 0..maximum; solo se usa en Normal, Paused y Error
    void update(State state, quint64 value = 0, quint64 maximum = 0);

private:
    bool ensure();
    void release();

    QWidget *m_window;
    ITaskbarList3 *m_taskbar = nullptr;
    State m_state = Hidden;
    quint64 m_value = 0;
    quint64 m_maximum = 0;
    bool m_applied = false;
};
