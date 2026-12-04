#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class ToastCard;

// Avisos emergentes propios: tarjetas en la esquina inferior derecha de la
// pantalla, siempre encima de las demás ventanas (aunque BatDownloader esté
// minimizado o en la bandeja) y sin quitar el foco a lo que estés haciendo.
// Se apilan hacia arriba, se cierran solas y al pulsarlas ejecutan una acción.
class Toast : public QObject
{
    Q_OBJECT
public:
    enum Kind { Info, Link, Done, Warning, Error };

    static Toast *instance();

    void show(Kind kind, const QString &title, const QString &message, std::function<void()> onClick = {},
              int timeoutMs = 7000);

private:
    using QObject::QObject;
    void relayout();
    void removeCard(ToastCard *card);

    QList<QPointer<ToastCard>> m_cards; // el primero, el más reciente (abajo del todo)
    friend class ToastCard;
};
