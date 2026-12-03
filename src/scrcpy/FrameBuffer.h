#pragma once

#include <QImage>
#include <QMutex>
#include <QMutexLocker>

namespace dl {

class LatestFrameBuffer {
public:
    QImage& acquireWriteBuffer(int width, int height) {
        if (m_writeBuf.width() != width || m_writeBuf.height() != height ||
            m_writeBuf.format() != QImage::Format_RGB32) {
            m_writeBuf = QImage(width, height, QImage::Format_RGB32);
        }
        return m_writeBuf;
    }

    void commitWriteBuffer() {
        QMutexLocker locker(&m_mutex);
        m_writeBuf.swap(m_readyBuf);
        m_hasNew = true;
    }

    bool consumeLatest(QImage& displayBuf) {
        QMutexLocker locker(&m_mutex);
        if (!m_hasNew || m_readyBuf.isNull()) {
            return false;
        }
        displayBuf.swap(m_readyBuf);
        m_hasNew = false;
        return true;
    }

    bool hasNewFrame() const {
        QMutexLocker locker(&m_mutex);
        return m_hasNew;
    }

    void clear() {
        QMutexLocker locker(&m_mutex);
        m_readyBuf = QImage();
        m_hasNew = false;
    }

private:
    mutable QMutex m_mutex;
    QImage m_writeBuf;
    QImage m_readyBuf;
    bool m_hasNew = false;
};

} // namespace dl
