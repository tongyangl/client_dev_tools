#include "ui/UpdateDialog.h"

#include "core/BuildConfig.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace dl {

UpdateDialog::UpdateDialog(const UpdateRelease& release, UpdateService* service, QWidget* parent)
    : QDialog(parent),
      m_release(release),
      m_service(service) {
    setWindowTitle(QStringLiteral("发现新版本"));
    setWindowModality(Qt::WindowModal);
    resize(520, 400);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(10);

    m_headerLabel = new QLabel(
        QStringLiteral("DroidLens %1 可用（当前版本 %2）")
            .arg(release.version, QString::fromLatin1(dl::build::version)),
        this);
    QFont hf = m_headerLabel->font();
    hf.setPixelSize(15);
    hf.setWeight(QFont::DemiBold);
    m_headerLabel->setFont(hf);
    root->addWidget(m_headerLabel);

    const double sizeMb = static_cast<double>(release.size) / (1024.0 * 1024.0);
    m_statusLabel = new QLabel(
        QStringLiteral("安装包大小: %1 MB · 最低系统: macOS %2")
            .arg(sizeMb, 0, 'f', 1)
            .arg(release.minimumOs),
        this);
    m_statusLabel->setProperty("muted", true);
    root->addWidget(m_statusLabel);

    m_notesEdit = new QPlainTextEdit(this);
    m_notesEdit->setReadOnly(true);
    m_notesEdit->setPlainText(release.releaseNotes);
    root->addWidget(m_notesEdit, 1);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(false);
    root->addWidget(m_progressBar);

    auto* btnRow = new QHBoxLayout();
    m_cancelBtn = new QPushButton(QStringLiteral("稍后再说"), this);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_service && m_service->isDownloading()) {
            m_service->cancelDownload();
        }
        reject();
    });

    m_primaryBtn = new QPushButton(QStringLiteral("下载并校验安装包"), this);
    m_primaryBtn->setProperty("role", QStringLiteral("accentSolid"));
    connect(m_primaryBtn, &QPushButton::clicked, this, [this]() {
        if (!m_downloadedPath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_downloadedPath));
            accept();
            return;
        }
        startDownload();
    });

    btnRow->addStretch(1);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_primaryBtn);
    root->addLayout(btnRow);

    if (m_service) {
        connect(m_service, &UpdateService::downloadProgress, this, &UpdateDialog::onDownloadProgress);
        connect(m_service, &UpdateService::downloadFinished, this, &UpdateDialog::onDownloadFinished);
        connect(m_service, &UpdateService::downloadFailed, this, &UpdateDialog::onDownloadFailed);
    }
}

void UpdateDialog::startDownload() {
    if (!m_service) return;
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString fileName = QStringLiteral("DroidLens-%1-arm64.dmg").arg(m_release.version);
    const QString dest = downloads + QLatin1Char('/') + fileName;

    m_progressBar->setVisible(true);
    m_progressBar->setValue(0);
    m_primaryBtn->setEnabled(false);
    m_primaryBtn->setText(QStringLiteral("正在下载…"));
    m_cancelBtn->setText(QStringLiteral("取消下载"));
    m_statusLabel->setText(QStringLiteral("正在下载并增量校验 SHA-256…"));

    m_service->downloadRelease(m_release, dest);
}

void UpdateDialog::onDownloadProgress(qint64 received, qint64 total) {
    if (total > 0) {
        const int pct = static_cast<int>((received * 100) / total);
        m_progressBar->setValue(qBound(0, pct, 100));
        m_statusLabel->setText(
            QStringLiteral("已下载 %1 / %2 MB (%3%)")
                .arg(received / (1024.0 * 1024.0), 0, 'f', 1)
                .arg(total / (1024.0 * 1024.0), 0, 'f', 1)
                .arg(pct));
    }
}

void UpdateDialog::onDownloadFinished(const QString& localPath) {
    m_downloadedPath = localPath;
    m_progressBar->setValue(100);
    m_statusLabel->setText(QStringLiteral("SHA-256 校验通过！文件已保存至 ") + localPath);
    m_primaryBtn->setEnabled(true);
    m_primaryBtn->setText(QStringLiteral("打开安装包"));
    m_cancelBtn->setText(QStringLiteral("关闭"));
}

void UpdateDialog::onDownloadFailed(const QString& reason) {
    m_statusLabel->setText(QStringLiteral("下载失败: ") + reason);
    m_primaryBtn->setEnabled(true);
    m_primaryBtn->setText(QStringLiteral("重试下载"));
    m_cancelBtn->setText(QStringLiteral("关闭"));
}

} // namespace dl
