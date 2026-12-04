#include "TaskbarProgress.h"

#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

TaskbarProgress::TaskbarProgress(QWidget *window)
    : QObject(window)
    , m_window(window)
{
}

TaskbarProgress::~TaskbarProgress()
{
    // Sin tocar la ventana: se destruye a la vez y su botón desaparece con ella
    release();
}

bool TaskbarProgress::ensure()
{
#ifdef Q_OS_WIN
    if (m_taskbar)
        return true;
    // Qt ya inicializa COM en el hilo de la interfaz
    ITaskbarList3 *list = nullptr;
    if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&list))) || !list)
        return false;
    if (FAILED(list->HrInit())) {
        list->Release();
        return false;
    }
    m_taskbar = list;
    return true;
#else
    return false;
#endif
}

void TaskbarProgress::release()
{
#ifdef Q_OS_WIN
    if (m_taskbar) {
        m_taskbar->Release();
        m_taskbar = nullptr;
    }
#endif
}

void TaskbarProgress::update(State state, quint64 value, quint64 maximum)
{
    if (maximum == 0 && (state == Normal || state == Paused || state == Error))
        state = Indeterminate;
    value = qMin(value, maximum);
    // Sin cambios: no se vuelve a llamar (evita parpadeos)
    if (m_applied && state == m_state && value == m_value && maximum == m_maximum)
        return;
#ifdef Q_OS_WIN
    if (!m_window || !ensure())
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    TBPFLAG flag = TBPF_NOPROGRESS;
    switch (state) {
    case Hidden: flag = TBPF_NOPROGRESS; break;
    case Normal: flag = TBPF_NORMAL; break;
    case Indeterminate: flag = TBPF_INDETERMINATE; break;
    case Paused: flag = TBPF_PAUSED; break;
    case Error: flag = TBPF_ERROR; break;
    }
    HRESULT hr = S_OK;
    // SetProgressValue cambia el estado a Normal si estaba oculto o indeterminado:
    // primero el valor y después el estado (así Paused/Error se respetan)
    if (state == Normal || state == Paused || state == Error)
        hr = m_taskbar->SetProgressValue(hwnd, value, maximum);
    if (SUCCEEDED(hr))
        hr = m_taskbar->SetProgressState(hwnd, flag);
    if (FAILED(hr)) {
        // Explorer reiniciado o botón aún sin crear: se reintenta en la siguiente llamada
        release();
        m_applied = false;
        return;
    }
#endif
    m_state = state;
    m_value = value;
    m_maximum = maximum;
    m_applied = true;
}
