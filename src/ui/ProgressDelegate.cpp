#include "ProgressDelegate.h"

#include "app/Theme.h"
#include "core/PackageModel.h"

#include <QApplication>
#include <QLocale>
#include <QPainter>

void ProgressDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    opt.text.clear();
    QApplication::style()->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    const int value = index.data(PackageModel::ProgressRole).toInt();
    const int state = index.data(PackageModel::StateRole).toInt();
    const Theme::Colors &c = Theme::colors();
    const QRect r = option.rect.adjusted(3, 3, -3, -3);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(c.backgroundAlt);
    painter->drawRoundedRect(r, 3, 3);
    if (value > 0) {
        QRect fill = r;
        fill.setWidth(qMax(2, r.width() * value / 1000));
        QColor color = c.function;
        if (value >= 1000)
            color = c.added.darker(115);
        if (state == int(LinkState::Failed) || state == int(LinkState::ExtractFailed))
            color = c.removed;
        else if (state == int(LinkState::Paused))
            color = c.muted;
        painter->setBrush(color);
        painter->drawRoundedRect(fill, 3, 3);
    }
    painter->setPen(c.foreground);
    const QString text = value < 0 ? QString() : QLocale().toString(value / 10.0, 'f', value >= 1000 ? 0 : 1) + QStringLiteral("%");
    painter->drawText(r, Qt::AlignCenter, text);
    painter->restore();
}
