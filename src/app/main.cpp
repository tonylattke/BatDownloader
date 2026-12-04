#include "Language.h"
#include "MainWindow.h"
#include "SingleInstance.h"
#include "Theme.h"
#include "browser/BrowserService.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QTimer>

int main(int argc, char *argv[])
{
    // Qt WebEngine necesita compartir el contexto OpenGL entre ventanas
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("BatDownloader"));
    QApplication::setOrganizationName(QStringLiteral("BatDownloader"));
    QApplication::setApplicationVersion(QStringLiteral(BATDOWNLOADER_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/logo.png")));
    // En Linux el escritorio toma el icono de batdownloader.desktop, no de la ventana
    QGuiApplication::setDesktopFileName(QStringLiteral("batdownloader"));
    // Con la ventana oculta en la bandeja la aplicación sigue viva
    QApplication::setQuitOnLastWindowClosed(false);

    // Antes de crear ninguna ventana (y de la ayuda de la línea de órdenes)
    Language::install(&app);

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("main", "BatDownloader: gestor de descargas"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QCoreApplication::translate("main", "enlaces"),
                                 QCoreApplication::translate("main", "Enlaces (o archivos .txt con enlaces) para el Capturador."),
                                 QStringLiteral("[enlaces...]"));
    // Uso interno: la aplicación se reinicia (cambio de idioma) y espera a que se cierre la anterior
    QCommandLineOption restartOption(QStringLiteral("restart"));
    restartOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(restartOption);
    parser.process(app);

    // Si ya hay una ventana abierta, los enlaces van a ella
    const QStringList arguments = parser.positionalArguments();
    SingleInstance instance;
    if (!instance.start(arguments, parser.isSet(restartOption) ? 20000 : 100))
        return 0;

    Theme::apply(app);
    BrowserService::instance()->init();

    MainWindow window;
    window.show();
    QObject::connect(&instance, &SingleInstance::openRequested, &window, [&window](const QStringList &requested) {
        if (!requested.isEmpty())
            window.openArguments(requested);
        if (window.isMinimized() || !window.isVisible())
            window.showNormal();
        window.raise();
        window.activateWindow();
    });
    QObject::connect(&app, &QGuiApplication::commitDataRequest, &window, [&window] { window.saveState(); });
    window.openArguments(arguments);
    QTimer::singleShot(0, &window, [&window] { window.startupAutoStart(); });

    return app.exec();
}
