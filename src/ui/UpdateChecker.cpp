#include "ui/UpdateChecker.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QDateTime>
#include <QWidget>

static const char *kRepo = "https://github.com/regemarkfp/RegemarkPresent";

UpdateChecker::UpdateChecker(QWidget *window)
    : QObject(window), m_window(window), m_net(new QNetworkAccessManager(this)) {}

bool UpdateChecker::isNewer(const QString &a, const QString &b)
{
    const QStringList x = a.split('.'), y = b.split('.');
    for (int i = 0; i < 3; ++i) {
        const int p = x.value(i).toInt(), q = y.value(i).toInt();
        if (p != q) return p > q;
    }
    return false;
}

QString UpdateChecker::versionFromTagUrl(const QUrl &url)
{
    static const QRegularExpression re(QStringLiteral("/releases/tag/v(\\d+\\.\\d+\\.\\d+)$"));
    const auto m = re.match(url.path());
    return m.hasMatch() ? m.captured(1) : QString();
}

QUrl UpdateChecker::installerUrl(const QString &version)
{
    return QUrl(QStringLiteral("%1/releases/download/v%2/RegemarkPresent-%2-Setup.exe").arg(kRepo, version));
}

void UpdateChecker::check(bool byHand)
{
    if (m_busy) return;
    QSettings s;
    if (!byHand) {
        const qint64 last = s.value("updates/lastCheck").toLongLong();
        if (QDateTime::currentSecsSinceEpoch() - last < 20 * 3600) return;
    }
    s.setValue("updates/lastCheck", QDateTime::currentSecsSinceEpoch());

    QNetworkRequest req(QUrl(QStringLiteral("%1/releases/latest").arg(kRepo)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Regemark Present/%1").arg(RP_VERSION));
    req.setTransferTimeout(15000);
    m_busy = true;
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, byHand] {
        reply->deleteLater();
        m_busy = false;
        const QUrl to = reply->url().resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl());
        const QString latest = versionFromTagUrl(to);
        if (latest.isEmpty()) {
            if (byHand)
                QMessageBox::warning(m_window, tr("Check for updates"),
                    tr("Could not check for updates (%1). Check the internet connection and try again.")
                        .arg(reply->error() != QNetworkReply::NoError ? reply->errorString() : tr("no release found")));
            return;
        }
        if (!isNewer(latest, QStringLiteral(RP_VERSION))) {
            if (byHand)
                QMessageBox::information(m_window, tr("Check for updates"),
                    tr("Regemark Present is up to date.\nThis is version %1, the newest one.").arg(RP_VERSION));
            return;
        }
        if (!byHand && QSettings().value("updates/skip").toString() == latest) return;
        offer(latest, byHand);
    });
}

void UpdateChecker::offer(const QString &version, bool byHand)
{
    Q_UNUSED(byHand);
    QMessageBox box(m_window);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(tr("Update available"));
#ifdef Q_OS_WIN
    box.setText(tr("Regemark Present %1 is available (this is %2).\n\nUpdate now? It downloads the installer, "
                   "starts it and closes Regemark Present. Your library and settings stay.").arg(version, RP_VERSION));
    QPushButton *now = box.addButton(tr("Update now"), QMessageBox::AcceptRole);
#else
    box.setText(tr("Regemark Present %1 is available (this is %2).\n\nOpen the download page?").arg(version, RP_VERSION));
    QPushButton *now = box.addButton(tr("Open download page"), QMessageBox::AcceptRole);
#endif
    QPushButton *later = box.addButton(tr("Later"), QMessageBox::RejectRole);
    box.setDefaultButton(now);
    box.exec();
    Q_UNUSED(later);
    if (box.clickedButton() != now) {
        QSettings().setValue("updates/skip", version);   // the quiet check at start asks again for the next version
        return;
    }
#ifdef Q_OS_WIN
    download(version);
#else
    QDesktopServices::openUrl(QUrl(QStringLiteral("%1/releases/tag/v%2").arg(kRepo, version)));
#endif
}

void UpdateChecker::download(const QString &version)
{
    const QString file = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                             .filePath(QStringLiteral("RegemarkPresent-%1-Setup.exe").arg(version));
    QNetworkRequest req(installerUrl(version));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Regemark Present/%1").arg(RP_VERSION));
    auto *progress = new QProgressDialog(tr("Downloading Regemark Present %1…").arg(version), tr("Cancel"), 0, 100, m_window);
    progress->setWindowTitle(tr("Updating"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setValue(0);
    m_busy = true;
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::downloadProgress, progress, [progress](qint64 got, qint64 total) {
        if (total > 0) progress->setValue(int(got * 100 / total));
    });
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, progress, file] {
        reply->deleteLater();
        progress->deleteLater();
        m_busy = false;
        if (reply->error() == QNetworkReply::OperationCanceledError) return;
        const QByteArray data = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || data.size() < 1024 * 1024) {
            QMessageBox::warning(m_window, tr("The update did not work"),
                tr("The installer did not download (%1). You can also download it from the Regemark Present page on GitHub.")
                    .arg(reply->error() != QNetworkReply::NoError ? reply->errorString() : tr("the file is incomplete")));
            return;
        }
        QFile f(file);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
            QMessageBox::warning(m_window, tr("The update did not work"), tr("Could not save %1.").arg(file));
            return;
        }
        f.close();
        // The installer asks Windows for administrator rights (UAC), then replaces the program.
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(file))) {
            QMessageBox::warning(m_window, tr("The update did not work"), tr("Could not start %1.").arg(file));
            return;
        }
        m_window->close();   // asks to save anything unsaved first, like closing the window by hand
    });
}
