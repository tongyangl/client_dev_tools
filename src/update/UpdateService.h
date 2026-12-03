#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVersionNumber>

#include <cstdint>

class QNetworkAccessManager;
class QNetworkReply;
class QSaveFile;
class QTimer;
class QCryptographicHash;

namespace dl {

struct UpdateRelease {
    QString version;
    QString channel;
    QString minimumOs;
    QUrl downloadUrl;
    QString releaseNotes;
    qint64 size = 0;
    QString sha256;
    QString publishedAt;
};

class UpdateService : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 kManifestLimit = 128 * 1024;
    static constexpr qint64 kDownloadLimit = 1024LL * 1024 * 1024;
    static constexpr qint64 kChunkSize = 64 * 1024;
    static constexpr int kMaxReleaseNotesChars = 32000;
    static constexpr int kMaxReleaseNotesLines = 512;

    explicit UpdateService(QObject* parent = nullptr);
    ~UpdateService() override;

    static QString resolveFeedUrl();
    static bool isValidHttpsUrl(const QUrl& url);
    static bool isSupportedArchitecture();

    static bool parseStrictSemVer(const QString& versionStr, int& major, int& minor, int& patch);
    static int compareSemVer(const QString& a, const QString& b);
    static bool isOsVersionSatisfied(const QString& minimumOs, const QVersionNumber& currentOs);

    enum class ManifestResult {
        UpdateAvailable,
        UpToDate,
        Invalid,
    };

    static ManifestResult parseAndValidateManifest(const QByteArray& rawJson,
                                                   const QString& currentVersion,
                                                   const QVersionNumber& currentOs,
                                                   UpdateRelease* releaseOut,
                                                   QString* errorOut);

    void checkForUpdates(const QString& feedUrlOverride = {});
    void cancelCheck();

    void downloadRelease(const UpdateRelease& release, const QString& destinationPath);
    void cancelDownload();

    bool isChecking() const { return m_checkReply != nullptr; }
    bool isDownloading() const { return m_downloadReply != nullptr; }

signals:
    void updateAvailable(const dl::UpdateRelease& release);
    void upToDate(const QString& currentVersion);
    void checkFailed(const QString& reason);

    void downloadProgress(qint64 receivedBytes, qint64 totalBytes);
    void downloadFinished(const QString& localFilePath);
    void downloadFailed(const QString& reason);

private:
    void cleanupCheck();
    void cleanupDownload(bool discardFile);

    QNetworkAccessManager* m_nam = nullptr;

    QNetworkReply* m_checkReply = nullptr;
    QByteArray m_checkBuffer;
    QTimer* m_checkInactivityTimer = nullptr;
    QTimer* m_checkTotalTimer = nullptr;

    QNetworkReply* m_downloadReply = nullptr;
    QSaveFile* m_saveFile = nullptr;
    QCryptographicHash* m_hasher = nullptr;
    UpdateRelease m_activeRelease;
    QString m_destPath;
    qint64 m_downloadedBytes = 0;
    QTimer* m_downloadInactivityTimer = nullptr;
    QTimer* m_downloadTotalTimer = nullptr;
};

} // namespace dl
