#include "ClipboardMonitor.h"

#include "LinkUtils.h"

#include <QClipboard>
#include <QGuiApplication>

ClipboardMonitor::ClipboardMonitor(QObject *parent)
    : QObject(parent)
{
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardMonitor::onChanged);
}

void ClipboardMonitor::setEnabled(bool enabled)
{
    m_enabled = enabled;
    // Lo que ya estaba copiado al activarlo no cuenta
    if (enabled)
        m_last = QGuiApplication::clipboard()->text();
}

void ClipboardMonitor::onChanged()
{
    if (!m_enabled)
        return;
    const QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty() || text == m_last)
        return;
    m_last = text;
    if (!LinkUtils::extractUrls(text).isEmpty())
        Q_EMIT linksFound(text);
}
