#pragma once

#include "MediaExtractor.h"
#include "decrypter/LinkCrawler.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

// Pestaña "Redes sociales": pegar un tweet, post, reel, story o vídeo, ver la
// vista previa de todo lo que contiene y descargar lo elegido con la calidad elegida.
class SocialTab : public QWidget
{
    Q_OBJECT
public:
    explicit SocialTab(QWidget *parent = nullptr);
    void analyze(const QString &url);

Q_SIGNALS:
    void downloadRequested(const QList<CrawledLink> &links, const CrawlOptions &options);
    void openInBrowser(const QUrl &url);

private:
    void showItems(const QList<MediaItem> &items);
    void loadThumbnail(int row, const QString &url);
    void download(bool startNow);
    void setBusy(bool busy, const QString &message = {});

    QLineEdit *m_url;
    QPushButton *m_analyze;
    QComboBox *m_quality;
    QLabel *m_status;
    QListWidget *m_grid;
    QPushButton *m_download;
    QPushButton *m_toGrabber;
    MediaExtractor *m_extractor;
    QList<MediaItem> m_items;
    QString m_source;
    int m_generation = 0;
};
