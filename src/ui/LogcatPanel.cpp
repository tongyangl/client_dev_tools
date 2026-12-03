#include "ui/LogcatPanel.h"

#include "ui/ActionFeedback.h"
#include "ui/ThemeManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace dl {

LogRingModel::LogRingModel(QObject* parent) : QAbstractListModel(parent) {}

bool LogRingModel::matchesEntry(const LogEntry& e) const {
    if (LogcatStreamer::levelWeight(e.level) < m_minLevel) return false;
    if (!m_pidFilter.isEmpty() && e.pid != m_pidFilter) return false;
    if (!m_keyword.isEmpty()) {
        if (m_useRegex && m_regex.isValid()) {
            return m_regex.match(e.rawLine).hasMatch();
        }
        return e.tag.contains(m_keyword, Qt::CaseInsensitive) ||
               e.message.contains(m_keyword, Qt::CaseInsensitive) ||
               e.rawLine.contains(m_keyword, Qt::CaseInsensitive);
    }
    return true;
}

void LogRingModel::appendBatch(const QVector<LogEntry>& batch) {
    if (batch.isEmpty()) return;

    const bool willOverflow = (m_all.size() + static_cast<size_t>(batch.size()) > kMaxEntries);
    if (willOverflow) {
        beginResetModel();
        for (const LogEntry& e : batch) {
            if (m_all.size() >= kMaxEntries) m_all.pop_front();
            m_all.push_back(e);
        }
        rebuildFiltered();
        endResetModel();
        return;
    }

    std::vector<size_t> newMatches;
    newMatches.reserve(static_cast<size_t>(batch.size()));
    for (const LogEntry& e : batch) {
        const size_t idx = m_all.size();
        m_all.push_back(e);
        if (matchesEntry(m_all.back())) {
            newMatches.push_back(idx);
        }
    }
    if (!newMatches.empty()) {
        const int first = static_cast<int>(m_filtered.size());
        const int last = first + static_cast<int>(newMatches.size()) - 1;
        beginInsertRows(QModelIndex(), first, last);
        m_filtered.insert(m_filtered.end(), newMatches.begin(), newMatches.end());
        endInsertRows();
    }
}

void LogRingModel::clear() {
    beginResetModel();
    m_all.clear();
    m_filtered.clear();
    endResetModel();
}

void LogRingModel::setFilter(int minLevelWeight, const QString& keyword, bool useRegex, const QString& pidFilter) {
    beginResetModel();
    m_minLevel = minLevelWeight;
    m_keyword = keyword.trimmed();
    m_useRegex = useRegex;
    m_pidFilter = pidFilter.trimmed();
    if (m_useRegex && !m_keyword.isEmpty()) {
        m_regex = QRegularExpression(m_keyword, QRegularExpression::CaseInsensitiveOption);
    } else {
        m_regex = QRegularExpression();
    }
    rebuildFiltered();
    endResetModel();
}

void LogRingModel::rebuildFiltered() {
    m_filtered.clear();
    m_filtered.reserve(m_all.size());
    for (size_t i = 0; i < m_all.size(); ++i) {
        if (matchesEntry(m_all[i])) {
            m_filtered.push_back(i);
        }
    }
}

QString LogRingModel::exportFilteredText() const {
    QString out;
    out.reserve(static_cast<qsizetype>(m_filtered.size()) * 96);
    for (size_t idx : m_filtered) {
        out.append(m_all[idx].rawLine);
        out.append(QLatin1Char('\n'));
    }
    return out;
}

int LogRingModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(m_filtered.size());
}

QVariant LogRingModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || static_cast<size_t>(index.row()) >= m_filtered.size()) {
        return {};
    }
    const LogEntry& e = m_all[m_filtered[static_cast<size_t>(index.row())]];
    if (role == Qt::DisplayRole) {
        if (!e.timestamp.isEmpty() && !e.tag.isEmpty()) {
            return QStringLiteral("%1 %2 %3/%4: %5")
                .arg(e.timestamp, e.pid.leftJustified(5), QString(e.level), e.tag, e.message);
        }
        return e.rawLine;
    }
    if (role == Qt::ForegroundRole) {
        const auto& c = ThemeManager::instance().colors();
        switch (e.level.toUpper().toLatin1()) {
        case 'E':
        case 'F':
        case 'A': return c.danger;
        case 'W': return c.warning;
        case 'D': return QColor(QStringLiteral("#64D2FF"));
        case 'V': return c.textSecondary;
        default:  return c.textPrimary;
        }
    }
    return {};
}

LogcatPanel::LogcatPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);

    m_toggleBtn = new QPushButton(QStringLiteral("开始采集"), this);
    m_toggleBtn->setProperty("role", QStringLiteral("accentSoft"));
    connect(m_toggleBtn, &QPushButton::clicked, this, [this]() {
        if (m_streaming) emit stopRequested();
        else emit startRequested();
    });

    m_clearBtn = new QPushButton(QStringLiteral("清空"), this);
    connect(m_clearBtn, &QPushButton::clicked, this, &LogcatPanel::clearLogs);

    m_levelCombo = new QComboBox(this);
    m_levelCombo->addItem(QStringLiteral("Verbose"), 0);
    m_levelCombo->addItem(QStringLiteral("Debug"), 1);
    m_levelCombo->addItem(QStringLiteral("Info"), 2);
    m_levelCombo->addItem(QStringLiteral("Warn"), 3);
    m_levelCombo->addItem(QStringLiteral("Error"), 4);
    m_levelCombo->addItem(QStringLiteral("Fatal"), 5);
    connect(m_levelCombo, &QComboBox::currentIndexChanged, this, [this]() { applyFilter(); });

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤关键词 / Tag…"));
    m_filterEdit->setClearButtonEnabled(true);
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this]() { applyFilter(); });

    m_regexCheck = new QCheckBox(QStringLiteral("正则"), this);
    connect(m_regexCheck, &QCheckBox::toggled, this, [this]() { applyFilter(); });

    m_pidCheck = new QCheckBox(QStringLiteral("仅当前 PID"), this);
    connect(m_pidCheck, &QCheckBox::toggled, this, [this]() { applyFilter(); });

    m_autoScrollCheck = new QCheckBox(QStringLiteral("自动滚动"), this);
    m_autoScrollCheck->setChecked(true);

    m_exportBtn = new QPushButton(QStringLiteral("导出"), this);
    connect(m_exportBtn, &QPushButton::clicked, this, &LogcatPanel::exportLogsAsync);

    m_countLabel = new QLabel(QStringLiteral("0 / 8000"), this);
    m_countLabel->setProperty("muted", true);

    bar->addWidget(m_toggleBtn);
    bar->addWidget(m_clearBtn);
    bar->addWidget(m_levelCombo);
    bar->addWidget(m_filterEdit, 1);
    bar->addWidget(m_regexCheck);
    bar->addWidget(m_pidCheck);
    bar->addWidget(m_autoScrollCheck);
    bar->addWidget(m_exportBtn);
    bar->addWidget(m_countLabel);
    root->addLayout(bar);

    m_model = new LogRingModel(this);
    m_listView = new QListView(this);
    m_listView->setUniformItemSizes(true);
    m_listView->setModel(m_model);
    QFont mono(QStringLiteral("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(11);
    m_listView->setFont(mono);
    root->addWidget(m_listView, 1);
}

void LogcatPanel::setDevice(const DeviceInfo& device) {
    m_device = device;
    m_currentPid.clear();
    m_pidCheck->setVisible(device.platform == DevicePlatform::Android);
    if (device.platform != DevicePlatform::Android) {
        m_pidCheck->setChecked(false);
    }
    applyFilter();
}

void LogcatPanel::setCurrentAppPid(const QString& pid) {
    m_currentPid = pid;
    if (m_pidCheck->isChecked()) {
        applyFilter();
    }
}

void LogcatPanel::setStreaming(bool active) {
    m_streaming = active;
    m_toggleBtn->setText(active ? QStringLiteral("暂停采集") : QStringLiteral("开始采集"));
}

void LogcatPanel::appendEntries(const QVector<LogEntry>& entries) {
    m_model->appendBatch(entries);
    m_countLabel->setText(QStringLiteral("%1 / %2").arg(m_model->rowCount()).arg(m_model->totalCount()));
    if (m_autoScrollCheck->isChecked() && m_model->rowCount() > 0) {
        m_listView->scrollToBottom();
    }
}

void LogcatPanel::clearLogs() {
    m_model->clear();
    m_countLabel->setText(QStringLiteral("0 / 0"));
}

void LogcatPanel::applyFilter() {
    const int minLvl = m_levelCombo->currentData().toInt();
    const QString pid = m_pidCheck->isChecked() ? m_currentPid : QString();
    m_model->setFilter(minLvl, m_filterEdit->text(), m_regexCheck->isChecked(), pid);
    m_countLabel->setText(QStringLiteral("%1 / %2").arg(m_model->rowCount()).arg(m_model->totalCount()));
}

void LogcatPanel::exportLogsAsync() {
    const QString defName = QStringLiteral("droidlens_log_%1.txt")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出日志"),
                                                      dir + QLatin1Char('/') + defName,
                                                      QStringLiteral("Text (*.txt *.log)"));
    if (path.isEmpty()) return;

    const QByteArray payload = m_model->exportFilteredText().toUtf8();
    runActionInBackground(
        this,
        [path, payload]() -> QString {
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly)) {
                return f.errorString();
            }
            f.write(payload);
            if (!f.commit()) {
                return f.errorString();
            }
            return {};
        },
        [this, path](const QString& err) {
            if (err.isEmpty()) {
                emit statusFeedback(QStringLiteral("日志已导出至 ") + path);
            } else {
                showActionError(this, QStringLiteral("导出日志失败"), err);
            }
        });
}

} // namespace dl
