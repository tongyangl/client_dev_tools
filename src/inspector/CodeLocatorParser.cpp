#include "inspector/CodeLocatorParser.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <zlib.h>

namespace dl {

namespace {

QJsonValue pick(const QJsonObject& obj, std::initializer_list<const char*> keys) {
    for (const char* key : keys) {
        const auto it = obj.constFind(QLatin1String(key));
        if (it != obj.constEnd() && !it.value().isUndefined() && !it.value().isNull()) {
            return it.value();
        }
    }
    return {};
}

QString pickString(const QJsonObject& obj, std::initializer_list<const char*> keys, const QString& def = {}) {
    const QJsonValue v = pick(obj, keys);
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(v.toDouble());
    return def;
}

int pickInt(const QJsonObject& obj, std::initializer_list<const char*> keys, int def = 0) {
    const QJsonValue v = pick(obj, keys);
    if (v.isDouble()) return static_cast<int>(std::lround(v.toDouble()));
    if (v.isString()) {
        bool ok = false;
        const int parsed = v.toString().toInt(&ok);
        return ok ? parsed : def;
    }
    return def;
}

double pickDouble(const QJsonObject& obj, std::initializer_list<const char*> keys, double def = 0.0) {
    const QJsonValue v = pick(obj, keys);
    if (v.isDouble()) return v.toDouble();
    if (v.isString()) {
        bool ok = false;
        const double parsed = v.toString().toDouble(&ok);
        return ok ? parsed : def;
    }
    return def;
}

bool pickBool(const QJsonObject& obj, std::initializer_list<const char*> keys, bool def = false) {
    const QJsonValue v = pick(obj, keys);
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) return v.toInt() != 0;
    if (v.isString()) {
        const QString s = v.toString().trimmed().toLower();
        return s == QStringLiteral("true") || s == QStringLiteral("1");
    }
    return def;
}

QString pickColor(const QJsonObject& obj, std::initializer_list<const char*> keys) {
    const QJsonValue v = pick(obj, keys);
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty() || s == QStringLiteral("0")) return {};
        if (s.startsWith(QLatin1Char('#'))) return s.toUpper();
        bool ok = false;
        const qint64 num = s.toLongLong(&ok);
        if (ok) {
            return CodeLocatorParser::formatArgbIntToHex(static_cast<int32_t>(num));
        }
        return s;
    }
    if (v.isDouble()) {
        const int32_t argb = static_cast<int32_t>(static_cast<int64_t>(v.toDouble()));
        if (argb == 0) return {};
        return CodeLocatorParser::formatArgbIntToHex(argb);
    }
    return {};
}

QString shellSingleQuote(const QString& s) {
    QString out = s;
    out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}

void parseViewRecursive(const QJsonObject& obj,
                        uint32_t parentId,
                        int parentOriginX,
                        int parentOriginY,
                        bool parentVisible,
                        const QRect& screenRect,
                        const QString& pkgName,
                        ViewTreeArena& arena) {
    UiNode node;
    node.packageName = pkgName;
    node.resourceId = pickString(obj, {"idStr", "resourceId", "ac"});
    node.shortId = UiNode::computeShortId(node.resourceId);
    node.className = pickString(obj, {"className", "ag"});
    node.shortClass = UiNode::computeShortClass(node.className);
    node.text = pickString(obj, {"text", "aq"});
    node.contentDesc = pickString(obj, {"contentDescription", "contentDesc"});
    node.viewType = pickInt(obj, {"type", "aa"}, 0);
    node.memAddr = pickString(obj, {"memAddr", "af"});
    node.backgroundColor = pickColor(obj, {"backgroundColor", "ap"});
    node.textColor = pickColor(obj, {"textColor", "as"});
    node.drawableTag = pickString(obj, {"drawableTag", "al"});

    const double textSize = pickDouble(obj, {"textSize", "at"}, -1.0);
    node.textSizeSp = textSize > 0.0 ? static_cast<float>(textSize) : -1.0f;

    const double alpha = pickDouble(obj, {"alpha", "ae"}, 1.0);
    node.alpha = static_cast<float>(std::clamp(alpha, 0.0, 1.0));

    const QString extra1 = pickString(obj, {"extraInfo", "ah"});
    const QString extra2 = pickString(obj, {"an"});
    node.extraInfo = !extra1.isEmpty() ? extra1 : extra2;

    node.padding.left = pickInt(obj, {"paddingLeft", "t"}, 0);
    node.padding.top = pickInt(obj, {"paddingTop", "r"}, 0);
    node.padding.right = pickInt(obj, {"paddingRight", "u"}, 0);
    node.padding.bottom = pickInt(obj, {"paddingBottom", "s"}, 0);

    node.margin.left = pickInt(obj, {"marginLeft", "x"}, 0);
    node.margin.top = pickInt(obj, {"marginTop", "v"}, 0);
    node.margin.right = pickInt(obj, {"marginRight", "y"}, 0);
    node.margin.bottom = pickInt(obj, {"marginBottom", "w"}, 0);

    // Draw bounds vs relative bounds accumulation
    const int drawL = pickInt(obj, {"drawLeft", "p"}, 0);
    const int drawT = pickInt(obj, {"drawTop", "n"}, 0);
    const int drawR = pickInt(obj, {"drawRight", "q"}, 0);
    const int drawB = pickInt(obj, {"drawBottom", "o"}, 0);

    const int relL = pickInt(obj, {"left", "d"}, 0);
    const int relT = pickInt(obj, {"top", "f"}, 0);
    const int relR = pickInt(obj, {"right", "e"}, 0);
    const int relB = pickInt(obj, {"bottom", "g"}, 0);
    const int w = pickInt(obj, {"width", "z"}, relR > relL ? (relR - relL) : 0);
    const int h = pickInt(obj, {"height", "a0"}, relB > relT ? (relB - relT) : 0);

    const int offX = pickInt(obj, {"offsetX", "c"}, 0);
    const int offY = pickInt(obj, {"offsetY", "b"}, 0);
    const int transX = static_cast<int>(std::lround(pickDouble(obj, {"translationX", "l"}, 0.0)));
    const int transY = static_cast<int>(std::lround(pickDouble(obj, {"translationY", "m"}, 0.0)));
    const int scrollX = pickInt(obj, {"scrollX", "h"}, 0);
    const int scrollY = pickInt(obj, {"scrollY", "i"}, 0);

    int absL = 0, absT = 0, absR = 0, absB = 0;
    const bool hasDrawBounds = (drawR > drawL && drawB > drawT);
    if (hasDrawBounds) {
        absL = drawL;
        absT = drawT;
        absR = drawR;
        absB = drawB;
    } else {
        absL = parentOriginX + relL + offX + transX;
        absT = parentOriginY + relT + offY + transY;
        absR = (relR > relL) ? (parentOriginX + relR + offX + transX) : (absL + w);
        absB = (relB > relT) ? (parentOriginY + relB + offY + transY) : (absT + h);
    }

    if (absR > absL && absB > absT) {
        node.bounds = QRect(QPoint(absL, absT), QPoint(absR - 1, absB - 1));
    }

    // Visibility handling: "V"/"I"/"G" or numeric 0/4/8
    const QJsonValue visVal = pick(obj, {"visibility", "ab"});
    QChar visChar = QLatin1Char('V');
    if (visVal.isString()) {
        const QString vs = visVal.toString().trimmed().toUpper();
        if (vs.startsWith(QLatin1Char('G')) || vs == QStringLiteral("8")) visChar = QLatin1Char('G');
        else if (vs.startsWith(QLatin1Char('I')) || vs == QStringLiteral("4")) visChar = QLatin1Char('I');
        else visChar = QLatin1Char('V');
    } else if (visVal.isDouble()) {
        const int vi = visVal.toInt(0);
        if (vi == 8) visChar = QLatin1Char('G');
        else if (vi == 4) visChar = QLatin1Char('I');
        else visChar = QLatin1Char('V');
    }
    node.visibilityChar = visChar;

    const bool selfVisible = parentVisible && (visChar == QLatin1Char('V')) && (node.alpha > 0.001f);
    bool onScreen = !node.bounds.isEmpty();
    if (onScreen && !screenRect.isEmpty()) {
        onScreen = node.bounds.intersects(screenRect);
    }

    uint32_t flags = UiFlagNone;
    if (selfVisible && onScreen) flags |= UiFlagVisible;
    if (pickBool(obj, {"clickable", "a1"}, false)) flags |= UiFlagClickable;
    if (pickBool(obj, {"enabled", "a7"}, true)) flags |= UiFlagEnabled;
    if (pickBool(obj, {"focusable", "a3"}, false)) flags |= UiFlagFocusable;
    if (pickBool(obj, {"selected", "a5"}, false)) flags |= UiFlagSelected;
    if (pickBool(obj, {"scrollable"}, false)) flags |= UiFlagScrollable;
    node.flags = flags;

    const uint32_t nodeId = arena.addNode(parentId, std::move(node));

    const int childOriginX = absL - scrollX;
    const int childOriginY = absT - scrollY;
    const QJsonArray children = pick(obj, {"children", "a"}).toArray();
    for (const QJsonValue& childVal : children) {
        if (childVal.isObject()) {
            parseViewRecursive(childVal.toObject(), nodeId, childOriginX, childOriginY,
                               selfVisible, screenRect, pkgName, arena);
        }
    }
}

} // namespace

QString CodeLocatorParser::encodeShellArgs(const QJsonObject& obj) {
    const QByteArray json = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(
        json.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QByteArray CodeLocatorParser::gunzip(const QByteArray& compressed, QString* errorOut) {
    if (compressed.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("GZIP 数据为空");
        return {};
    }

    z_stream strm{};
    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(compressed.constData()));
    strm.avail_in = static_cast<uInt>(compressed.size());

    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
        if (errorOut) *errorOut = QStringLiteral("zlib inflateInit2 初始化失败");
        return {};
    }

    QByteArray out;
    char buf[16384];
    int ret = Z_OK;
    constexpr qsizetype kMaxUncompressed = 64 * 1024 * 1024;

    while (ret == Z_OK) {
        strm.next_out = reinterpret_cast<Bytef*>(buf);
        strm.avail_out = sizeof(buf);
        ret = inflate(&strm, Z_NO_FLUSH);
        const size_t have = sizeof(buf) - strm.avail_out;
        if (have > 0) {
            if (out.size() + static_cast<qsizetype>(have) > kMaxUncompressed) {
                inflateEnd(&strm);
                if (errorOut) *errorOut = QStringLiteral("解压后数据超过 64MB 安全上限");
                return {};
            }
            out.append(buf, static_cast<qsizetype>(have));
        }
    }

    inflateEnd(&strm);
    if (ret != Z_STREAM_END) {
        if (errorOut) *errorOut = QStringLiteral("GZIP 解压失败 (code=%1)").arg(ret);
        return {};
    }
    return out;
}

QByteArray CodeLocatorParser::decodePayload(const QByteArray& raw, QString* errorOut) {
    const QByteArray trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("CodeLocator 载荷为空");
        return {};
    }

    // 1. Plain JSON
    if (trimmed.startsWith('{') || trimmed.startsWith('[')) {
        return trimmed;
    }

    // 2. Raw GZIP (0x1F 0x8B)
    if (trimmed.size() >= 2 &&
        static_cast<uint8_t>(trimmed.at(0)) == 0x1F &&
        static_cast<uint8_t>(trimmed.at(1)) == 0x8B) {
        return gunzip(trimmed, errorOut);
    }

    // 3. Base64 (URL-Safe or Standard), optionally followed by GZIP
    QByteArray decoded;
    if (trimmed.contains('-') || trimmed.contains('_')) {
        decoded = QByteArray::fromBase64(trimmed, QByteArray::Base64UrlEncoding);
    } else {
        decoded = QByteArray::fromBase64(trimmed, QByteArray::Base64Encoding);
    }
    if (decoded.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("CodeLocator Base64 解码失败");
        return {};
    }
    if (decoded.size() >= 2 &&
        static_cast<uint8_t>(decoded.at(0)) == 0x1F &&
        static_cast<uint8_t>(decoded.at(1)) == 0x8B) {
        return gunzip(decoded, errorOut);
    }
    if (decoded.trimmed().startsWith('{') || decoded.trimmed().startsWith('[')) {
        return decoded.trimmed();
    }

    if (errorOut) *errorOut = QStringLiteral("无法识别的 CodeLocator 载荷格式");
    return {};
}

CodeLocatorBroadcastData CodeLocatorParser::extractBroadcastData(const QString& broadcastStdout) {
    CodeLocatorBroadcastData res;
    const qsizetype bcIdx = broadcastStdout.indexOf(QStringLiteral("Broadcast completed:"));
    if (bcIdx < 0) {
        res.error = QStringLiteral("未检测到 CodeLocator 广播响应（应用可能未集成 CodeLocator SDK）");
        return res;
    }

    const QString tail = broadcastStdout.mid(bcIdx);
    const qsizetype dataIdx = tail.indexOf(QStringLiteral("data=\""));
    if (dataIdx < 0) {
        res.error = QStringLiteral("CodeLocator 广播返回为空（未包含 data 字段）");
        return res;
    }

    const qsizetype contentStart = dataIdx + 6;
    const qsizetype contentEnd = tail.lastIndexOf(QLatin1Char('"'));
    if (contentEnd <= contentStart) {
        res.error = QStringLiteral("CodeLocator 广播 data 引号不完整");
        return res;
    }

    QString dataStr = tail.mid(contentStart, contentEnd - contentStart).trimmed();
    if (dataStr.isEmpty()) {
        res.error = QStringLiteral("CodeLocator 广播 data 内容为空");
        return res;
    }

    // Unwrap outer wrapper JSON: {"code":0,"data":"FP:..."} or escaped {\"code\":0,...}
    if (dataStr.startsWith(QLatin1Char('{'))) {
        QJsonParseError pe;
        QJsonDocument doc = QJsonDocument::fromJson(dataStr.toUtf8(), &pe);
        if (pe.error != QJsonParseError::NoError && dataStr.contains(QStringLiteral("\\\""))) {
            QString unescaped = dataStr;
            unescaped.replace(QStringLiteral("\\\""), QStringLiteral("\""));
            unescaped.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
            doc = QJsonDocument::fromJson(unescaped.toUtf8(), &pe);
        }
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject obj = doc.object();
            if (obj.contains(QStringLiteral("code")) && obj.value(QStringLiteral("code")).toInt(0) != 0) {
                const QString msg = obj.value(QStringLiteral("msg")).toString();
                res.error = msg.isEmpty() ? QStringLiteral("CodeLocator 返回错误码") : msg;
                return res;
            }
            if (obj.contains(QStringLiteral("data"))) {
                const QJsonValue dv = obj.value(QStringLiteral("data"));
                if (dv.isString()) {
                    dataStr = dv.toString().trimmed();
                } else if (dv.isObject()) {
                    res.ok = true;
                    res.isFilePath = false;
                    res.inlinePayload = QJsonDocument(dv.toObject()).toJson(QJsonDocument::Compact);
                    return res;
                }
            }
        }
    }

    if (dataStr.startsWith(QStringLiteral("FP:"))) {
        res.ok = true;
        res.isFilePath = true;
        res.filePath = dataStr.mid(3).trimmed();
        return res;
    }
    if (dataStr.startsWith(QStringLiteral("FILE:"))) {
        res.ok = true;
        res.isFilePath = true;
        res.filePath = dataStr.mid(5).trimmed();
        return res;
    }
    if (dataStr.startsWith(QLatin1Char('/'))) {
        res.ok = true;
        res.isFilePath = true;
        res.filePath = dataStr;
        return res;
    }

    res.ok = true;
    res.isFilePath = false;
    res.inlinePayload = dataStr.toUtf8();
    return res;
}

QString CodeLocatorParser::buildRemoteFileReadScript(const QString& remotePath) {
    QFileInfo fi(remotePath);
    const QString dir = fi.path();
    const QString base = fi.completeBaseName();
    const QString suffix = fi.suffix().isEmpty() ? QString() : (QLatin1Char('.') + fi.suffix());

    // Match exact path plus Android 11+ MediaStore duplicate pattern: '<dir>/<stem> ('*')'<ext>
    const QString exactQuoted = shellSingleQuote(remotePath);
    const QString dupPrefix = shellSingleQuote(dir + QLatin1Char('/') + base + QStringLiteral(" ("));
    const QString dupSuffix = shellSingleQuote(QLatin1Char(')') + suffix);

    return QStringLiteral(
               "set --; "
               "for f in %1 %2*%3; do "
               "  if [ -s \"$f\" ]; then set -- \"$@\" \"$f\"; fi; "
               "done; "
               "if [ \"$#\" -eq 0 ]; then echo DL_FILE_NOT_FOUND; exit 1; fi; "
               "latest=$(ls -1t \"$@\" 2>/dev/null | head -n 1); "
               "if [ -n \"$latest\" ] && [ -s \"$latest\" ]; then cat \"$latest\"; "
               "else echo DL_FILE_NOT_FOUND; exit 1; fi")
        .arg(exactQuoted, dupPrefix, dupSuffix);
}

bool CodeLocatorParser::parse(const QByteArray& rawData, ViewTreeArena& arena, QString* errorOut) {
    arena.clear();
    arena.setSourceEngine(QStringLiteral("CodeLocator"));

    QString decErr;
    const QByteArray jsonBytes = decodePayload(rawData, &decErr);
    if (jsonBytes.isEmpty()) {
        if (errorOut) *errorOut = decErr;
        return false;
    }

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("CodeLocator JSON 解析失败: ") + pe.errorString();
        return false;
    }

    QJsonObject root = doc.object();
    // Unwrap outer {code, data} if still wrapped
    if (root.contains(QStringLiteral("data")) && root.value(QStringLiteral("data")).isObject()) {
        root = root.value(QStringLiteral("data")).toObject();
    }

    const QString pkgName = pickString(root, {"packageName", "bd"});
    const int screenW = pickInt(root, {"screenWidth", "bq", "bs", "bw"}, 0);
    const int screenH = pickInt(root, {"screenHeight", "br", "bt", "bx"}, 0);
    const QRect screenRect = (screenW > 0 && screenH > 0) ? QRect(0, 0, screenW, screenH) : QRect();

    arena.setPackageName(pkgName);
    if (screenW > 0 && screenH > 0) {
        arena.setScreenSize(QSize(screenW, screenH));
    }

    const QJsonObject actObj = pick(root, {"activity", "b7"}).toObject();
    QString actName = pickString(actObj, {"className", "activityName", "ag"});
    arena.setActivityName(actName);

    QJsonArray decorViews = pick(actObj, {"decorViews", "cj"}).toArray();
    if (decorViews.isEmpty()) {
        decorViews = pick(root, {"decorViews", "cj"}).toArray();
    }

    if (!decorViews.isEmpty()) {
        for (const QJsonValue& dv : decorViews) {
            if (dv.isObject()) {
                parseViewRecursive(dv.toObject(), kInvalidNode, 0, 0, true, screenRect, pkgName, arena);
            }
        }
    } else if (root.contains(QStringLiteral("children")) || root.contains(QStringLiteral("a")) ||
               root.contains(QStringLiteral("className")) || root.contains(QStringLiteral("ag"))) {
        parseViewRecursive(root, kInvalidNode, 0, 0, true, screenRect, pkgName, arena);
    }

    if (arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("CodeLocator 数据中未解析到任何 View 节点");
        return false;
    }
    return true;
}

bool CodeLocatorParser::parseHexColorToArgbInt(const QString& hex, int32_t& outArgb) {
    QString s = hex.trimmed();
    if (s.startsWith(QLatin1Char('#'))) {
        s = s.mid(1);
    }
    if (s.size() == 6) {
        s = QStringLiteral("FF") + s;
    }
    if (s.size() != 8) {
        return false;
    }
    bool ok = false;
    const uint32_t u = s.toUInt(&ok, 16);
    if (!ok) return false;
    outArgb = static_cast<int32_t>(u);
    return true;
}

QString CodeLocatorParser::formatArgbIntToHex(int32_t argb) {
    const uint32_t u = static_cast<uint32_t>(argb);
    return QString::asprintf("#%08X", u);
}

QString CodeLocatorParser::buildChangeViewCommandJson(const QString& memAddrHex,
                                                      const QVector<RuntimeEditOp>& ops,
                                                      QString* errorOut) {
    QString hex = memAddrHex.trimmed();
    if (hex.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
        hex = hex.mid(2);
    }
    bool ok = false;
    const uint32_t addrU32 = hex.toUInt(&ok, 16);
    if (!ok || hex.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("无效的 View 内存地址: ") + memAddrHex;
        return {};
    }
    if (ops.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("没有待修改的属性项");
        return {};
    }

    QJsonArray opList;
    for (const RuntimeEditOp& op : ops) {
        QJsonObject item;
        item.insert(QStringLiteral("d7"), op.editType);
        item.insert(QStringLiteral("d8"), op.args);
        opList.append(item);
    }

    QJsonObject inner;
    inner.insert(QStringLiteral("aa"), QStringLiteral("V"));
    inner.insert(QStringLiteral("d4"), static_cast<int32_t>(addrU32));
    inner.insert(QStringLiteral("d5"), opList);

    QJsonObject outer;
    outer.insert(QStringLiteral("codeLocator_change_view"),
                 QString::fromUtf8(QJsonDocument(inner).toJson(QJsonDocument::Compact)));
    return QString::fromUtf8(QJsonDocument(outer).toJson(QJsonDocument::Compact));
}

QString CodeLocatorParser::buildChangeViewShellArgs(const QString& memAddrHex,
                                                    const QVector<RuntimeEditOp>& ops,
                                                    QString* errorOut) {
    const QString json = buildChangeViewCommandJson(memAddrHex, ops, errorOut);
    if (json.isEmpty()) return {};
    return QString::fromLatin1(
        json.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

} // namespace dl
