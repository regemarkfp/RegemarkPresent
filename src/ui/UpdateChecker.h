#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QWidget;

// Help → Check for updates, and a quiet check once a day at start.
// Reads the newest release from github.com/regemarkfp/RegemarkPresent/releases/latest (a redirect to
// .../releases/tag/vX.Y.Z, so no GitHub API rate limit), then offers to download the installer, start it and close.
class UpdateChecker : public QObject {
    Q_OBJECT
public:
    explicit UpdateChecker(QWidget *window);

    void check(bool byHand);

    // helpers (tested in the self-test)
    static bool isNewer(const QString &a, const QString &b);          // a newer than b ("0.5.0" vs "0.4.1")
    static QString versionFromTagUrl(const QUrl &url);                 // ".../releases/tag/v0.5.0" → "0.5.0"
    static QUrl installerUrl(const QString &version);

private:
    void offer(const QString &version, bool byHand);
    void download(const QString &version);

    QWidget *m_window;
    QNetworkAccessManager *m_net;
    bool m_busy = false;
};
