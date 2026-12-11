#pragma once
#include "tray_parser_p.h"
#include <QDBusArgument>
#include <QDBusVariant>
#include <QVariantMap>
#include <QList>
#include <utility>
namespace TrayParser {
class ReadScope {
public:
    enum Kind { Structure, Array, Map, MapEntry };
    ReadScope(const QDBusArgument &arg, Kind kind) : m_arg(arg), m_kind(kind) {
        switch (kind) {
        case Structure: m_arg.beginStructure(); break;
        case Array: m_arg.beginArray(); break;
        case Map: m_arg.beginMap(); break;
        case MapEntry: m_arg.beginMapEntry(); break;
        }
    }
    ~ReadScope() {
        switch (m_kind) {
        case Structure: m_arg.endStructure(); break;
        case Array: m_arg.endArray(); break;
        case Map: m_arg.endMap(); break;
        case MapEntry: m_arg.endMapEntry(); break;
        }
    }
    ReadScope(const ReadScope &) = delete;
    ReadScope &operator=(const ReadScope &) = delete;
private:
    const QDBusArgument &m_arg;
    Kind m_kind;
};
struct MenuNode {
    int id = 0;
    QVariantMap props;
    QList<MenuNode> children;
};
inline bool readMenu(const QDBusArgument &arg, MenuNode *out, Budget &budget,
                     int depth = 0, int childLimit = MaxNodes)
{
    if (!out || !budget.take(depth) || arg.currentSignature() != QLatin1String("(ia{sv}av)")) return false;
    ReadScope structure(arg, ReadScope::Structure);
    arg >> out->id;
    {
        ReadScope map(arg, ReadScope::Map);
        int properties = 0;
        while (!arg.atEnd()) {
            if (++properties > 16) return false;
            QString key;
            QDBusVariant value;
            {
                ReadScope entry(arg, ReadScope::MapEntry);
                arg >> key >> value;
            }
            // GetLayout requests only these small scalar properties. Never retain
            // unsolicited image data or other compound property values.
            static const QStringList keys{QStringLiteral("visible"), QStringLiteral("enabled"),
                QStringLiteral("type"), QStringLiteral("label"), QStringLiteral("icon-name"),
                QStringLiteral("children-display"), QStringLiteral("toggle-type"), QStringLiteral("toggle-state")};
            if (keys.contains(key)) {
                const int type = value.variant().metaType().id();
                if (type != QMetaType::QString && type != QMetaType::Bool && type != QMetaType::Int) return false;
                if (type == QMetaType::QString && value.variant().toString().size() > 1024) return false;
                out->props.insert(key, value.variant());
            }
        }
    }
    ReadScope array(arg, ReadScope::Array);
    while (!arg.atEnd() && budget.remaining > 0 && depth < MaxDepth && out->children.size() < childLimit) {
        QDBusVariant child;
        arg >> child;
        if (!child.variant().canConvert<QDBusArgument>()) return false;
        MenuNode node;
        if (!readMenu(child.variant().value<QDBusArgument>(), &node, budget, depth + 1, childLimit)) return false;
        out->children.append(std::move(node));
    }
    // The remainder stays in the lazy argument; no unbounded sibling drain.
    return true;
}
inline QStringList menuProperties()
{
    return {QStringLiteral("visible"), QStringLiteral("enabled"), QStringLiteral("type"),
        QStringLiteral("label"), QStringLiteral("icon-name"), QStringLiteral("children-display"),
        QStringLiteral("toggle-type"), QStringLiteral("toggle-state")};
}
}
