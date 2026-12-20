#pragma once

#include <QList>
#include <QString>

// The bindable component catalogue a theme is validated against (project
// brief, section 3.1). A theme never touches PlayerClient directly: it names a
// component and a field, and the builder maps that pair to a QML expression
// against the host's state mirror. Entries that exist in the brief's catalogue
// but are not produced by this core yet stay in the table with
// supported = false so the load error can say why.

namespace nyx::theme {

enum class ValueKind { Number, String, Enum, Bool, List, Object };

struct FieldInfo {
    QString name;            // e.g. "track.title"
    ValueKind kind = ValueKind::String;
    bool supported = true;   // false: declared by the brief, not produced yet
    QString expr;            // QML expression (against `player`, `nyx` or a literal)
    QString note;
};

struct CommandArg {
    QString name;
    ValueKind kind = ValueKind::Number;
    bool required = true;
};

struct CommandInfo {
    QString name;            // e.g. "volume.setMuted"
    bool supported = true;
    QString note;
    QList<CommandArg> args;
};

struct ComponentInfo {
    QString name;
    bool available = true;   // the value a "when" clause tests
    QString note;
    QList<FieldInfo> fields;
    QList<CommandInfo> commands;
};

struct SlotInfo {
    QString name;
    int dockWeight = 1;      // share of the fallback dock when substituted
};

const QList<ComponentInfo>& components();
const QList<SlotInfo>& slotTable();
const ComponentInfo* findComponent(const QString& name);
const FieldInfo* findField(const ComponentInfo& component, const QString& field);
const CommandInfo* findCommand(const QString& name);

QString valueKindName(ValueKind kind);
QString neutralConstant(ValueKind kind);

}  // namespace nyx::theme
