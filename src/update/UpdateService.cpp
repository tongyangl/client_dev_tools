#include "update/UpdateService.h"

#include "core/BuildConfig.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QOperatingSystemVersion>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSysInfo>
#include <QTimer>

namespace dl {

UpdateService::UpdateService(QObject* parent)
    : QObject(parent),
      m_nam(new QNetworkAccessManager(this)),
      m_checkInactivityTimer(new QTimer(this)),
      m_checkTotalTimer(new QTimer(this)),
      m_downloadInactivityTimer(new QTimer(this)),
      m_downloadTotalTimer(new QTimer(this)) {
    m_checkInactivityTimer->setSingleShot(true);
    m_checkTotalTimer->setSingleShot(true);
    m_downloadInactivityTimer->setSingleShot(true);
    m_downloadTotalTimer->setSingleShot(true);

    connect(m_checkInactivityTimer, &QTimer::timeout, this, [this]() {
        cleanupCheck();
        emit checkFailed(QStringLiteral("检查更新超时（单次响应超过 10 秒）"));
    });
    connect(m_checkTotalTimer, &QTimer::timeout, this, [this]() {
        cleanupCheck();
        emit checkFailed(QStringLiteral("检查更新总耗时超过 15 秒"));
    });
    connect(m_downloadInactivityTimer, &QTimer::timeout, this, [this]() {
        cleanupDownload(true);
        emit downloadFailed(QStringLiteral("下载安装包超时（30 秒无数据接收）"));
    });
    connect(m_downloadTotalTimer, &QTimer::timeout, this, [this]() {
        cleanupDownload(true);
        emit downloadFailed(QStringLiteral("下载安装包总耗时超过 30 分钟"));
    });
}

UpdateService::~UpdateService() {
    cleanupCheck();
    cleanupDownload(true);
}

QString UpdateService::resolveFeedUrl() {
    const QString envUrl = qEnvironmentVariable("DROIDLENS_UPDATE_FEED_URL").trimmed();
    if (!envUrl.isEmpty()) {
        return envUrl;
    }
    QSettings settings(QStringLiteral("DroidLens"), QStringLiteral("DroidLensMac"));
    const QString saved = settings.value(QStringLiteral("updates/feedUrl")).toString().trimmed();
    if (!saved.isEmpty()) {
        return saved;
    }
    return QString::fromLatin1(dl::build::updateFeedUrl).trimmed();
}

bool UpdateService::isValidHttpsUrl(const QUrl& url) {
    if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0) {
        return false;
    }
    if (url.host().trimmed().isEmpty()) {
        return false;
    }
    if (!url.userInfo().isEmpty() || !url.userName().isEmpty() || !url.password().isEmpty()) {
        return false;
    }
    if (url.hasFragment()) {
        return false;
    }
    return true;
}

bool UpdateService::isSupportedArchitecture() {
    return QSysInfo::currentCpuArchitecture().compare(QStringLiteral("arm64"), Qt::CaseInsensitive) == 0;
}

bool UpdateService::parseStrictSemVer(const QString& versionStr, int& major, int& minor, int& patch) {
    static const QRegularExpression re(
        QStringLiteral(R"(^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$)"));
    const auto match = re.match(versionStr.trimmed());
    if (!match.hasMatch()) {
        return false;
    }
    bool ok1 = false, ok2 = false, ok3 = false;
    major = match.captured(1).toInt(&ok1);
    minor = match.captured(2).toInt(&ok2);
    patch = match.captured(3).toInt(&ok3);
    return ok1 && ok2 && ok3;
}

int UpdateService::compareSemVer(const QString& a, const QString& b) {
    int a1 = 0, a2 = 0, a3 = 0;
    int b1 = 0, b2 = 0, b3 = 0;
    if (!parseStrictSemVer(a, a1, a2, a3) || !parseStrictSemVer(b, b1, b2, b3)) {
        return 0;
    }
    if (a1 != b1) return a1 < b1 ? -1 : 1;
    if (a2 != b2) return a2 < b2 ? -1 : 1;
    if (a3 != b3) return a3 < b3 ? -1 : 1;
    return 0;
}

bool UpdateService::isOsVersionSatisfied(const QString& minimumOs, const QVersionNumber& currentOs) {
    const QVersionNumber minVer = QVersionNumber::fromString(minimumOs.trimmed());
    if (minVer.isNull()) {
        return false;
    }
    return QVersionNumber::compare(currentOs, minVer) >= 0;
}

UpdateService::ManifestResult UpdateService::parseAndValidateManifest(
    const QByteArray& rawJson,
    const QString& currentVersion,
    const QVersionNumber& currentOs,
    UpdateRelease* releaseOut,
    QString* errorOut) {
    if (rawJson.isEmpty() || rawJson.size() > kManifestLimit) {
        if (errorOut) *errorOut = QStringLiteral("更新清单为空或超过 128 KiB 大小限制");
        return ManifestResult::Invalid;
    }

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 JSON 解析失败: ") + parseErr.errorString();
        return ManifestResult::Invalid;
    }

    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("schema_version")).toInt(-1) != 1) {
        if (errorOut) *errorOut = QStringLiteral("不支持的更新清单 schema_version");
        return ManifestResult::Invalid;
    }
    if (obj.value(QStringLiteral("product_id")).toString() != QString::fromLatin1(dl::build::productId)) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 product_id 不匹配");
        return ManifestResult::Invalid;
    }
    if (obj.value(QStringLiteral("channel")).toString() != QStringLiteral("stable")) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 channel 非 stable");
        return ManifestResult::Invalid;
    }
    if (obj.value(QStringLiteral("platform")).toString() != QStringLiteral("macos")) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 platform 非 macos");
        return ManifestResult::Invalid;
    }
    if (obj.value(QStringLiteral("arch")).toString() != QStringLiteral("arm64")) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 arch 非 arm64");
        return ManifestResult::Invalid;
    }

    const QString version = obj.value(QStringLiteral("version")).toString().trimmed();
    int maj = 0, min = 0, pat = 0;
    if (!parseStrictSemVer(version, maj, min, pat)) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 version 格式无效");
        return ManifestResult::Invalid;
    }

    const QString minimumOs = obj.value(QStringLiteral("minimum_os")).toString().trimmed();
    if (!isOsVersionSatisfied(minimumOs, currentOs)) {
        if (errorOut) *errorOut = QStringLiteral("新版本要求 macOS %1 及以上系统").arg(minimumOs);
        return ManifestResult::Invalid;
    }

    const QUrl downloadUrl(obj.value(QStringLiteral("download_url")).toString().trimmed());
    if (!isValidHttpsUrl(downloadUrl) ||
        !downloadUrl.path().endsWith(QStringLiteral(".dmg"), Qt::CaseInsensitive)) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 download_url 必须为合法 HTTPS .dmg 直链");
        return ManifestResult::Invalid;
    }

    const QString notes = obj.value(QStringLiteral("release_notes")).toString();
    const int lineCount = notes.count(QLatin1Char('\n')) + 1;
    if (notes.trimmed().isEmpty() || notes.size() > kMaxReleaseNotesChars ||
        lineCount >= kMaxReleaseNotesLines) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 release_notes 为空或超出长度/行数限制");
        return ManifestResult::Invalid;
    }

    const qint64 size = static_cast<qint64>(obj.value(QStringLiteral("size")).toDouble(-1));
    if (size <= 0 || size > kDownloadLimit) {
        if (errorOut) *errorOut = QStringLiteral("更新清单安装包大小无效或超过 1 GiB 限制");
        return ManifestResult::Invalid;
    }

    const QString sha256 = obj.value(QStringLiteral("sha256")).toString().trimmed();
    static const QRegularExpression shaRe(QStringLiteral("^[0-9a-f]{64}$"));
    if (!shaRe.match(sha256).hasMatch()) {
        if (errorOut) *errorOut = QStringLiteral("更新清单 sha256 必须为 64 位小写十六进制");
        return ManifestResult::Invalid;
    }

    if (compareSemVer(version, currentVersion) <= 0) {
        return ManifestResult::UpToDate;
    }

    if (releaseOut) {
        releaseOut->version = version;
        releaseOut->channel = QStringLiteral("stable");
        releaseOut->minimumOs = minimumOs;
        releaseOut->downloadUrl = downloadUrl;
        releaseOut->releaseNotes = notes;
        releaseOut->size = size;
        releaseOut->sha256 = sha256;
        releaseOut->publishedAt = obj.value(QStringLiteral("published_at")).toString().trimmed();
    }
    return ManifestResult::UpdateAvailable;
}

void UpdateService::checkForUpdates(const QString& feedUrlOverride) {
    cleanupCheck();

    if (!isSupportedArchitecture()) {
        emit checkFailed(QStringLiteral("当前仅支持 Apple Silicon (arm64) 自动更新检查"));
        return;
    }

    const QString urlStr = feedUrlOverride.trimmed().isEmpty() ? resolveFeedUrl() : feedUrlOverride.trimmed();
    if (urlStr.isEmpty()) {
        emit checkFailed(QStringLiteral("尚未配置更新源 URL"));
        return;
    }

    const QUrl url(urlStr);
    if (!isValidHttpsUrl(url)) {
        emit checkFailed(QStringLiteral("更新源 URL 必须为合法 HTTPS 地址且不包含凭据或锚点"));
        return;
    }

    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setRawHeader("Accept-Encoding", "identity");
    req.setRawHeader("User-Agent", QByteArray("DroidLens/") + dl::build::version);

    m_checkBuffer.clear();
    m_checkReply = m_nam->get(req);
    m_checkInactivityTimer->start(10000);
    m_checkTotalTimer->start(15000);

    connect(m_checkReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_checkReply) return;
        m_checkInactivityTimer->start(10000);
        const QByteArray chunk = m_checkReply->readAll();
        if (m_checkBuffer.size() + chunk.size() > kManifestLimit) {
            cleanupCheck();
            emit checkFailed(QStringLiteral("更新清单大小超过 128 KiB 限制"));
            return;
        }
        m_checkBuffer.append(chunk);
    });

    connect(m_checkReply, &QNetworkReply::finished, this, [this]() {
        if (!m_checkReply) return;
        const auto err = m_checkReply->error();
        const QString errStr = m_checkReply->errorString();
        const int httpStatus = m_checkReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = m_checkBuffer;
        cleanupCheck();

        if (err != QNetworkReply::NoError) {
            emit checkFailed(QStringLiteral("检查更新网络错误: ") + errStr);
            return;
        }
        if (httpStatus < 200 || httpStatus >= 300) {
            emit checkFailed(QStringLiteral("更新源返回异常 HTTP 状态码: %1").arg(httpStatus));
            return;
        }

        const auto os = QOperatingSystemVersion::current();
        const QVersionNumber curOs(os.majorVersion(), os.minorVersion(), os.microVersion());
        UpdateRelease release;
        QString validationError;
        const auto res = parseAndValidateManifest(
            payload, QString::fromLatin1(dl::build::version), curOs, &release, &validationError);
        if (res == ManifestResult::UpdateAvailable) {
            emit updateAvailable(release);
        } else if (res == ManifestResult::UpToDate) {
            emit upToDate(QString::fromLatin1(dl::build::version));
        } else {
            emit checkFailed(validationError);
        }
    });
}

void UpdateService::cancelCheck() {
    cleanupCheck();
}

void UpdateService::downloadRelease(const UpdateRelease& release, const QString& destinationPath) {
    cleanupDownload(true);

    if (!isValidHttpsUrl(release.downloadUrl)) {
        emit downloadFailed(QStringLiteral("安装包下载地址无效"));
        return;
    }
    if (release.size <= 0 || release.size > kDownloadLimit) {
        emit downloadFailed(QStringLiteral("安装包大小超出允许范围"));
        return;
    }

    QFileInfo destInfo(destinationPath);
    QDir().mkpath(destInfo.absolutePath());

    m_activeRelease = release;
    m_destPath = destinationPath;
    m_downloadedBytes = 0;

    m_saveFile = new QSaveFile(destinationPath);
    m_saveFile->setDirectWriteFallback(false);
    if (!m_saveFile->open(QIODevice::WriteOnly)) {
        const QString err = m_saveFile->errorString();
        cleanupDownload(true);
        emit downloadFailed(QStringLiteral("无法创建下载临时文件: ") + err);
        return;
    }

    m_hasher = new QCryptographicHash(QCryptographicHash::Sha256);

    QNetworkRequest req(release.downloadUrl);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setRawHeader("Accept-Encoding", "identity");
    req.setRawHeader("User-Agent", QByteArray("DroidLens/") + dl::build::version);

    m_downloadReply = m_nam->get(req);
    m_downloadInactivityTimer->start(30000);
    m_downloadTotalTimer->start(30 * 60 * 1000);

    connect(m_downloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_downloadReply || !m_saveFile || !m_hasher) return;
        m_downloadInactivityTimer->start(30000);
        while (m_downloadReply->bytesAvailable() > 0) {
            const QByteArray chunk = m_downloadReply->read(kChunkSize);
            if (chunk.isEmpty()) break;
            m_downloadedBytes += chunk.size();
            if (m_downloadedBytes > m_activeRelease.size || m_downloadedBytes > kDownloadLimit) {
                cleanupDownload(true);
                emit downloadFailed(QStringLiteral("下载体积超出清单声明大小，已中止"));
                return;
            }
            if (m_saveFile->write(chunk) != chunk.size()) {
                const QString err = m_saveFile->errorString();
                cleanupDownload(true);
                emit downloadFailed(QStringLiteral("写入安装包失败: ") + err);
                return;
            }
            m_hasher->addData(chunk);
            emit downloadProgress(m_downloadedBytes, m_activeRelease.size);
        }
    });

    connect(m_downloadReply, &QNetworkReply::finished, this, [this]() {
        if (!m_downloadReply || !m_saveFile || !m_hasher) return;
        const auto err = m_downloadReply->error();
        const QString errStr = m_downloadReply->errorString();
        const int httpStatus = m_downloadReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        if (err != QNetworkReply::NoError) {
            cleanupDownload(true);
            emit downloadFailed(QStringLiteral("下载失败: ") + errStr);
            return;
        }
        if (httpStatus < 200 || httpStatus >= 300) {
            cleanupDownload(true);
            emit downloadFailed(QStringLiteral("下载服务器返回异常状态码: %1").arg(httpStatus));
            return;
        }
        if (m_downloadedBytes != m_activeRelease.size) {
            cleanupDownload(true);
            emit downloadFailed(QStringLiteral("下载文件大小校验失败（期望 %1 字节，实际 %2 字节）")
                                    .arg(m_activeRelease.size)
                                    .arg(m_downloadedBytes));
            return;
        }

        const QString actualSha = QString::fromLatin1(m_hasher->result().toHex()).toLower();
        if (actualSha != m_activeRelease.sha256.toLower()) {
            cleanupDownload(true);
            emit downloadFailed(QStringLiteral("SHA-256 校验失败，安装包已丢弃"));
            return;
        }

        if (!m_saveFile->commit()) {
            const QString commitErr = m_saveFile->errorString();
            cleanupDownload(true);
            emit downloadFailed(QStringLiteral("原子写入安装包失败: ") + commitErr);
            return;
        }

        const QString finalPath = m_destPath;
        cleanupDownload(false);
        emit downloadFinished(finalPath);
    });
}

void UpdateService::cancelDownload() {
    cleanupDownload(true);
}

void UpdateService::cleanupCheck() {
    m_checkInactivityTimer->stop();
    m_checkTotalTimer->stop();
    if (m_checkReply) {
        m_checkReply->disconnect(this);
        m_checkReply->abort();
        m_checkReply->deleteLater();
        m_checkReply = nullptr;
    }
    m_checkBuffer.clear();
}

void UpdateService::cleanupDownload(bool discardFile) {
    m_downloadInactivityTimer->stop();
    m_downloadTotalTimer->stop();
    if (m_downloadReply) {
        m_downloadReply->disconnect(this);
        m_downloadReply->abort();
        m_downloadReply->deleteLater();
        m_downloadReply = nullptr;
    }
    if (m_saveFile) {
        if (discardFile) {
            m_saveFile->cancelWriting();
        }
        delete m_saveFile;
        m_saveFile = nullptr;
    }
    if (m_hasher) {
        delete m_hasher;
        m_hasher = nullptr;
    }
}

} // namespace dl
