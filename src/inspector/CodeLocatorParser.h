#pragma once

#include "inspector/ViewTreeArena.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <cstdint>

namespace dl {

struct CodeLocatorBroadcastData {
    bool ok = false;
    bool isFilePath = false;
    QString filePath;
    QByteArray inlinePayload;
    QString error;
};

struct RuntimeEditOp {
    QString editType; // T / TC / TS / B / A / VF / P
    QString args;
};

class CodeLocatorParser {
public:
    static QString encodeShellArgs(const QJsonObject& obj);
    static QByteArray decodePayload(const QByteArray& raw, QString* errorOut = nullptr);
    static QByteArray gunzip(const QByteArray& compressed, QString* errorOut = nullptr);

    static CodeLocatorBroadcastData extractBroadcastData(const QString& broadcastStdout);
    static QString buildRemoteFileReadScript(const QString& remotePath);

    static bool parse(const QByteArray& rawData, ViewTreeArena& arena, QString* errorOut = nullptr);

    static QString buildChangeViewCommandJson(const QString& memAddrHex,
                                              const QVector<RuntimeEditOp>& ops,
                                              QString* errorOut = nullptr);
    static QString buildChangeViewShellArgs(const QString& memAddrHex,
                                            const QVector<RuntimeEditOp>& ops,
                                            QString* errorOut = nullptr);

    static bool parseHexColorToArgbInt(const QString& hex, int32_t& outArgb);
    static QString formatArgbIntToHex(int32_t argb);
};

} // namespace dl
