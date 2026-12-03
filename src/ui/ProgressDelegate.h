#pragma once

#include <QStyledItemDelegate>

// Barra de progreso de la columna Progreso (como la de JDownloader)
class ProgressDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};
