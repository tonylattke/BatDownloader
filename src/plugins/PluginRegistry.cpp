#include "PluginRegistry.h"

PluginRegistry::PluginRegistry(QObject *parent)
    : QObject(parent)
{
}

void PluginRegistry::add(Plugin *plugin)
{
    plugin->setParent(this);
    m_plugins << plugin;
}

Plugin *PluginRegistry::find(const QUrl &url, const QString &forcedId) const
{
    if (!forcedId.isEmpty())
        if (Plugin *p = byId(forcedId))
            return p;
    for (Plugin *p : m_plugins)
        if (p->canHandle(url))
            return p;
    return nullptr;
}

Plugin *PluginRegistry::byId(const QString &id) const
{
    for (Plugin *p : m_plugins)
        if (p->id() == id)
            return p;
    return nullptr;
}
