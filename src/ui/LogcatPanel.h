#pragma once

#include "adb/LogcatStreamer.h"
#include "core/DeviceInfo.h"

#include <QAbstractListModel>
#include <QRegularExpression>
#include <QWidget>

#include <deque>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;

namespace dl {

class LogRingModel : public QAbstractListModel {
    Q_OBJECT
public:
    static constexpr size_t kMaxEntries = 8000;

    explicit LogRingModel(QObject* parent = nullptr);

    void appendBatch(const QVector<LogEntry>& batch);
    void clear();
    void setFilter(int minLevelWeight, const QString& keyword, bool useRegex, const QString& pidFilter);

    QString exportFilteredText() const;
    int totalCount() const { return static_cast<int>(m_all.size()); }

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    bool matchesEntry(const LogEntry& e) const;
    void rebuildFiltered();

    std::deque<LogEntry> m_all;
    std::vector<size_t> m_filtered;
    int m_minLevel = 0;
    QString m_keyword;
    bool m_useRegex = false;
    QRegularExpression m_regex;
    QString m_pidFilter;
};

class LogcatPanel : public QWidget {
    Q_OBJECT
public:
    explicit LogcatPanel(QWidget* parent = nullptr);

    void setDevice(const DeviceInfo& device);
    void setCurrentAppPid(const QString& pid);
    void setStreaming(bool active);
    void appendEntries(const QVector<LogEntry>& entries);
    void clearLogs();

signals:
    void startRequested();
    void stopRequested();
    void statusFeedback(const QString& message);

private:
    void applyFilter();
    void exportLogsAsync();

    DeviceInfo m_device;
    QString m_currentPid;
    bool m_streaming = false;

    LogRingModel* m_model = nullptr;
    QListView* m_listView = nullptr;
    QPushButton* m_toggleBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_exportBtn = nullptr;
    QComboBox* m_levelCombo = nullptr;
    QLineEdit* m_filterEdit = nullptr;
    QCheckBox* m_regexCheck = nullptr;
    QCheckBox* m_pidCheck = nullptr;
    QCheckBox* m_autoScrollCheck = nullptr;
    QLabel* m_countLabel = nullptr;
};

} // namespace dl
