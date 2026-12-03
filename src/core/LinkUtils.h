#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

// Funciones puras (sin red ni interfaz) sobre enlaces, nombres de archivo y
// archivos comprimidos. Se prueban en tests/test_core.cpp.
namespace LinkUtils {

// URLs http(s) que aparecen en un texto pegado, sin duplicados y en orden
QStringList extractUrls(const QString &text);

// Host sin "www." (p. ej. "rapidgator.net")
QString hostOf(const QUrl &url);

// Nombre de archivo probable a partir de la URL (último segmento, sin ".html" añadido por el hoster)
QString fileNameFromUrl(const QUrl &url);

// filename / filename* de una cabecera Content-Disposition ("" si no hay)
QString parseContentDisposition(const QByteArray &header);

// Quita los caracteres que no admite el sistema de archivos
QString sanitizeFileName(const QString &name);

// "nombre (1).ext", "nombre (2).ext"... el primero que no exista en dir
QString uniqueFileName(const QString &dir, const QString &name);

// Nombre de paquete para un archivo: sin extensión ni sufijo de volumen (.part1.rar, .7z.001...)
QString packageNameFromFile(const QString &fileName);

// true si el nombre es (un volumen de) un archivo comprimido que se puede extraer
bool isArchiveFile(const QString &fileName);

struct ArchiveSet {
    QString first;       // ruta del primer volumen (el que se pasa a 7-Zip)
    QStringList volumes; // todas las rutas del conjunto, incluida first
    QString baseName;    // nombre sin sufijos de volumen
};

// Agrupa las rutas en conjuntos de archivos comprimidos (rar multiparte, 7z.001...)
QList<ArchiveSet> findArchives(const QStringList &paths);

// Tamaños y tiempos con el formato de la interfaz
QString formatBytes(qint64 bytes);
QString formatSpeed(double bytesPerSecond);
QString formatEta(qint64 seconds);

// Expresiones regulares (una por línea, "##" = comentario) de un texto de opciones
QStringList regexLines(const QString &text);
// Líneas no vacías (lista de contraseñas)
QStringList nonEmptyLines(const QString &text);

} // namespace LinkUtils
