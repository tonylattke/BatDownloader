#pragma once

#include <functional>

#include "decrypter/LinkCrawler.h"

#include <QMainWindow>
#include <QPointer>

class BrowserTab;
class ClickNLoadServer;
class ClipboardMonitor;
class DownloadManager;
class ExtractionManager;
class FilecryptPlugin;
class InfoPanel;
class PackageModel;
class PackageView;
class PluginRegistry;
class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QSystemTrayIcon;
class QTabWidget;
class QTimer;
class QueueStore;
class SettingsPage;
class SocialTab;
class TaskbarProgress;
struct CnlPackage;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Enlaces o archivos recibidos por la línea de órdenes o desde otra instancia
    void openArguments(const QStringList &arguments);
    void startupAutoStart();
    void saveState();

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void buildPlugins();
    void buildUi();
    void buildToolbar();
    void buildTray();
    QWidget *buildDownloadsTab();
    QWidget *buildGrabberTab();
    void connectSignals();
    void applySettings(const QString &key);

    void showAddLinks(const QString &initial = {});
    void moveToDownloads(const QList<FilePackage *> &packages, bool start);
    void removeDownloads(const QList<DownloadLink *> &links, bool deleteFiles);
    void moveSelection(int mode);
    void buildDownloadsMenu(QMenu *menu);
    void buildGrabberMenu(QMenu *menu);
    void editPassword(const QList<FilePackage *> &packages, PackageModel *model);
    void onClickNLoad(const CnlPackage &package);
    // Abre archivos .dlc y listas de enlaces (.txt); devuelve el texto de las listas
    QString openFiles(const QStringList &paths);
    void openDlc(const QByteArray &data, const QString &sourceName, const QStringList &extraPasswords = {});
    void onAllFinished();
    void notify(const QString &title, const QString &message);
    // Aviso emergente; sin acción, al pulsarlo se muestra la ventana
    void popup(int kind, const QString &title, const QString &message, std::function<void()> onClick = {});
    void bringToFront(QWidget *tab = nullptr);
    void updateStatus();
    void cancelCountdown();
    PackageView *currentView() const;

    PackageModel *m_downloads;
    PackageModel *m_grabber;
    PluginRegistry *m_registry;
    DownloadManager *m_manager;
    LinkCrawler *m_crawler;
    ExtractionManager *m_extractor;
    QueueStore *m_store;
    ClickNLoadServer *m_cnl;
    FilecryptPlugin *m_filecrypt = nullptr;
    ClipboardMonitor *m_clipboard;

    QTabWidget *m_tabs = nullptr;
    PackageView *m_downloadsView = nullptr;
    PackageView *m_grabberView = nullptr;
    BrowserTab *m_browser = nullptr;
    SocialTab *m_social = nullptr;
    SettingsPage *m_settingsPage = nullptr;
    QLabel *m_grabberStatus = nullptr;
    QLabel *m_statusMessage = nullptr;
    QLabel *m_statusSpeed = nullptr;
    TaskbarProgress *m_taskbarProgress = nullptr;
    QLabel *m_statusCnl = nullptr;
    QPushButton *m_countdownCancel = nullptr;
    QTimer *m_countdownTimer = nullptr;
    int m_countdownLeft = 0;

    QAction *m_startAction = nullptr;
    QAction *m_stopAction = nullptr;
    QAction *m_clipboardAction = nullptr;
    QAction *m_shutdownAction = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    bool m_quitting = false;
    bool m_restarting = false; // cambio de idioma: al cerrar se abre de nuevo
};
