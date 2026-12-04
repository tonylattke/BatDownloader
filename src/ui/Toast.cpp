#include "Toast.h"

#include <QApplication>
#include <QEnterEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPropertyAnimation>
#include <QScreen>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

namespace {
constexpr int kWidth = 360;
constexpr int kMargin = 16;   // separación con el borde de la pantalla
constexpr int kSpacing = 10;  // entre tarjetas
constexpr int kMaxCards = 5;

struct Style {
    QString color;
    QString glyph;
};

Style styleFor(Toast::Kind kind)
{
    switch (kind) {
    case Toast::Link: return {QStringLiteral("#7aa8f0"), QStringLiteral("🔗")};
    case Toast::Done: return {QStringLiteral("#a8d07a"), QStringLiteral("✔")};
    case Toast::Warning: return {QStringLiteral("#f5c542"), QStringLiteral("!")};
    case Toast::Error: return {QStringLiteral("#e06c75"), QStringLiteral("✖")};
    case Toast::Info: break;
    }
    return {QStringLiteral("#5ec4d8"), QStringLiteral("i")};
}

// Como mucho tres líneas, cada una recortada con "..." al ancho disponible
QString elideLines(const QString &text, const QFontMetrics &fm, int width)
{
    QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    const bool more = lines.size() > 3;
    lines = lines.mid(0, 3);
    for (QString &line : lines)
        line = fm.elidedText(line.trimmed(), Qt::ElideMiddle, width);
    if (more)
        lines.last() += QStringLiteral(" ...");
    return lines.join(QLatin1Char('\n'));
}
} // namespace

class ToastCard : public QWidget
{
public:
    ToastCard(Toast::Kind kind, const QString &title, const QString &message, std::function<void()> onClick, int timeoutMs)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus)
        , m_onClick(std::move(onClick))
    {
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose);
        setFixedWidth(kWidth);
        if (m_onClick)
            setCursor(Qt::PointingHandCursor);

        const Style st = styleFor(kind);
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        auto *frame = new QFrame(this);
        frame->setObjectName(QStringLiteral("toast"));
        frame->setStyleSheet(QStringLiteral(
            "#toast { background:#22252d; border:1px solid #2e323c; border-left:4px solid %1; border-radius:8px; }"
            "#toast QLabel { background:transparent; border:none; }"
            "#glyph { color:#14161b; background:%1; border-radius:14px; font-weight:bold; font-size:13px; }"
            "#title { color:#d6d9e0; font-weight:bold; font-size:13px; }"
            "#message { color:#b8bdc8; font-size:12px; }"
            "#hint { color:#6c7382; font-size:11px; }"
            "QToolButton { color:#6c7382; background:transparent; border:none; font-size:13px; padding:0 2px; }"
            "QToolButton:hover { color:#d6d9e0; }").arg(st.color));
        outer->addWidget(frame);

        auto *row = new QHBoxLayout(frame);
        row->setContentsMargins(12, 10, 8, 10);
        row->setSpacing(10);
        auto *glyph = new QLabel(st.glyph, frame);
        glyph->setObjectName(QStringLiteral("glyph"));
        glyph->setFixedSize(28, 28);
        glyph->setAlignment(Qt::AlignCenter);
        row->addWidget(glyph, 0, Qt::AlignTop);

        auto *texts = new QVBoxLayout;
        texts->setSpacing(2);
        const int textWidth = kWidth - 12 - 28 - 10 - 8 - 24 - 8;
        auto *titleLabel = new QLabel(frame);
        titleLabel->setObjectName(QStringLiteral("title"));
        titleLabel->setText(titleLabel->fontMetrics().elidedText(title, Qt::ElideRight, textWidth));
        texts->addWidget(titleLabel);
        if (!message.isEmpty()) {
            auto *messageLabel = new QLabel(frame);
            messageLabel->setObjectName(QStringLiteral("message"));
            messageLabel->setText(elideLines(message, messageLabel->fontMetrics(), textWidth));
            messageLabel->setToolTip(message);
            texts->addWidget(messageLabel);
        }
        auto *hint = new QLabel(QStringLiteral("BatDownloader"), frame);
        hint->setObjectName(QStringLiteral("hint"));
        texts->addWidget(hint);
        row->addLayout(texts, 1);

        auto *close = new QToolButton(frame);
        close->setText(QStringLiteral("✕"));
        close->setCursor(Qt::ArrowCursor);
        close->setToolTip(QObject::tr("Cerrar"));
        QObject::connect(close, &QToolButton::clicked, this, [this] { dismiss(); });
        row->addWidget(close, 0, Qt::AlignTop);

        m_timer.setSingleShot(true);
        m_timer.setInterval(timeoutMs);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this] { dismiss(); });
        adjustSize();
    }

    void popUp()
    {
        setWindowOpacity(0.0);
        QWidget::show();
        auto *fade = new QPropertyAnimation(this, "windowOpacity", this);
        fade->setDuration(180);
        fade->setStartValue(0.0);
        fade->setEndValue(0.97);
        fade->start(QAbstractAnimation::DeleteWhenStopped);
        m_timer.start();
    }

    void dismiss()
    {
        if (m_closing)
            return;
        m_closing = true;
        m_timer.stop();
        Toast::instance()->removeCard(this);
        auto *fade = new QPropertyAnimation(this, "windowOpacity", this);
        fade->setDuration(200);
        fade->setStartValue(windowOpacity());
        fade->setEndValue(0.0);
        QObject::connect(fade, &QPropertyAnimation::finished, this, &QWidget::close);
        fade->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void slideTo(const QPoint &target)
    {
        if (!isVisible() || pos() == target) {
            move(target);
            return;
        }
        auto *anim = new QPropertyAnimation(this, "pos", this);
        anim->setDuration(160);
        anim->setStartValue(pos());
        anim->setEndValue(target);
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    // Con el ratón encima no se cierra (para poder leerla)
    void enterEvent(QEnterEvent *event) override
    {
        m_timer.stop();
        QWidget::enterEvent(event);
    }
    void leaveEvent(QEvent *event) override
    {
        if (!m_closing)
            m_timer.start(2500);
        QWidget::leaveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
            if (m_onClick)
                m_onClick();
            dismiss();
        }
        QWidget::mouseReleaseEvent(event);
    }

private:
    std::function<void()> m_onClick;
    QTimer m_timer;
    bool m_closing = false;
};

Toast *Toast::instance()
{
    static Toast *toast = new Toast(qApp);
    return toast;
}

void Toast::show(Kind kind, const QString &title, const QString &message, std::function<void()> onClick, int timeoutMs)
{
    auto *card = new ToastCard(kind, title, message, std::move(onClick), timeoutMs);
    m_cards.prepend(card);
    // Demasiadas a la vez: se va la más antigua
    while (m_cards.size() > kMaxCards) {
        QPointer<ToastCard> oldest = m_cards.takeLast();
        if (oldest)
            oldest->dismiss();
    }
    relayout();
    card->popUp();
}

void Toast::removeCard(ToastCard *card)
{
    m_cards.removeAll(QPointer<ToastCard>(card));
    m_cards.removeAll(QPointer<ToastCard>());
    relayout();
}

void Toast::relayout()
{
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect area = screen->availableGeometry(); // sin la barra de tareas
    int bottom = area.bottom() - kMargin;
    for (const QPointer<ToastCard> &card : std::as_const(m_cards)) {
        if (!card)
            continue;
        const QPoint target(area.right() - kMargin - card->width(), bottom - card->height());
        card->slideTo(target);
        bottom -= card->height() + kSpacing;
    }
}
