#pragma once

#include "Plugin.h"

#include <QList>
#include <QObject>

class PluginRegistry : public QObject
{
    Q_OBJECT
public:
    explicit PluginRegistry(QObject *parent = nullptr);

    // Se consultan en el orden en que se añaden: el genérico (direct) debe ir el último
    void add(Plugin *plugin);
    Plugin *find(const QUrl &url, const QString &forcedId = {}) const;
    Plugin *byId(const QString &id) const;
    const QList<Plugin *> &plugins() const { return m_plugins; }

private:
    QList<Plugin *> m_plugins;
};
