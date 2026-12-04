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
    // Enlaces que antes se mandaban al navegador (guardados así en la lista): si ahora
    // hay un plugin propio para ese hoster, se usa ese y se descarga sin navegador
    if (forcedId == QStringLiteral("browser")) {
        for (Plugin *p : m_plugins) {
            const QString id = p->id();
            if (id != QStringLiteral("browser") && id != QStringLiteral("direct") && !p->needsUser() && p->canHandle(url))
                return p;
        }
    }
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
