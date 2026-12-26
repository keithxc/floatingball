#ifndef PROFILE_JSON_P_H
#define PROFILE_JSON_P_H

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QString>
#include <QVector>

namespace ProfileJson {

// Precondition: the caller has enforced its byte limit and successfully parsed
// these exact bytes with QJsonDocument::fromJson. This is not a JSON validator.
inline bool uniqueKeys(const QByteArray &validJson)
{
    // Arrays need no frame: a key belongs to the innermost open object.
    QVector<QSet<QString>> objects;
    const char *bytes = validJson.constData();
    const qsizetype size = validJson.size();
    for (qsizetype i = 0; i < size; ++i) {
        if (bytes[i] == '{') {
            objects.append(QSet<QString>());
        } else if (bytes[i] == '}') {
            objects.removeLast();
        } else if (bytes[i] == '"') {
            const qsizetype start = i++;
            bool escaped = false;
            while (bytes[i] != '"') {
                if (bytes[i] == '\\') {
                    escaped = true;
                    i += 2;
                } else {
                    ++i;
                }
            }
            qsizetype next = i + 1;
            while (next < size && (bytes[next] == ' ' || bytes[next] == '\t'
                                  || bytes[next] == '\r' || bytes[next] == '\n'))
                ++next;
            if (next == size || bytes[next] != ':')
                continue;

            QString key;
            if (escaped) {
                // Reuse Qt's exact escape/UTF-16 semantics for this key alone;
                // never reparse its value (which may be large or deeply nested).
                QByteArray token("[");
                token.append(bytes + start, i - start + 1);
                token.append(']');
                key = QJsonDocument::fromJson(token).array().at(0).toString();
            } else {
                key = QString::fromUtf8(bytes + start + 1, i - start - 1);
            }
            auto &keys = objects.last();
            if (keys.contains(key))
                return false;
            keys.insert(key);
        }
    }
    return true;
}

} // namespace ProfileJson

#endif
