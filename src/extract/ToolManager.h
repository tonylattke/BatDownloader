#pragma once

#include <QObject>
#include <QString>

#include <functional>

// Programas externos que usa BatDownloader. Se buscan en este orden:
//  1. la ruta elegida en Opciones › Herramientas externas
//  2. <datos de la app>/tools (donde las descarga o actualiza la propia app)
//  3. <carpeta del ejecutable>/tools (las que deja build.bat / build.sh)
//  4. el PATH del sistema y rutas típicas (C:\Program Files\7-Zip)
class ToolManager : public QObject
{
    Q_OBJECT
public:
    enum Tool { YtDlp, GalleryDl, Ffmpeg, SevenZip };

    static ToolManager *instance();
    static QString key(Tool tool);          // "yt-dlp", "gallery-dl"...
    static QString displayName(Tool tool);
    static bool canDownload(Tool tool);     // la app puede descargarla sola

    QString path(Tool tool) const;          // "" si no está
    QString toolsDir() const;               // carpeta escribible para las descargadas

    void download(Tool tool, std::function<void(bool ok, const QString &message)> done);
    void version(Tool tool, QObject *context, std::function<void(const QString &version)> done) const;

    // cookies.txt del navegador integrado solo con esos dominios ("" si no hay cookies)
    QString exportCookies(const QStringList &domains) const;

Q_SIGNALS:
    void toolsChanged();

private:
    ToolManager();
};
