#include "exportmanager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

ExportManager::ExportManager(const QString &configPath,
                             const QStringList &searchPaths,
                             QObject *parent)
    : QObject(parent),
      m_configPath(configPath.isEmpty()
                       ? QDir::homePath() + QStringLiteral("/.config/omakord/config.json")
                       : configPath),
      m_searchPaths(searchPaths) {
    loadConfig();
    refreshTargets();
}

QString ExportManager::findBinary(const QStringList &names) const {
    for (const QString &name : names) {
        if (!m_searchPaths.isEmpty()) {
            const QString found = QStandardPaths::findExecutable(name, m_searchPaths);
            if (!found.isEmpty())
                return found;
        } else {
            const QString found = QStandardPaths::findExecutable(name);
            if (!found.isEmpty())
                return found;
        }
    }
    return {};
}

void ExportManager::refreshTargets() {
    m_targets.clear();

    struct Candidate {
        const char *id;
        const char *name;
        QStringList binaries;
    };
    const QList<Candidate> candidates = {
        {"reaper", "REAPER", {"reaper"}},
        {"mscore", "MuseScore", {"mscore", "mscore4", "musescore"}},
        {"ardour", "Ardour", {"ardour", "ardour8", "ardour7"}},
        {"bitwig-studio", "Bitwig Studio", {"bitwig-studio"}},
        {"xdg-open", "System Default", {"xdg-open"}},
    };

    for (const auto &c : candidates) {
        const QString cmd = findBinary(c.binaries);
        if (!cmd.isEmpty()) {
            m_targets.append(ExportTarget{
                QString::fromLatin1(c.id),
                QString::fromLatin1(c.name),
                cmd,
                {QStringLiteral("%f")},
                true,
            });
        }
    }

    for (auto custom : m_customTargets) {
        const QFileInfo info(custom.command);
        const QString resolved = info.isAbsolute()
            ? (info.exists() && info.isExecutable() ? custom.command : QString())
            : findBinary({custom.command});
        if (!resolved.isEmpty()) {
            custom.command = resolved;
            custom.available = true;
            m_targets.append(custom);
        }
    }

    if (m_defaultTargetId.isEmpty() || !findTarget(m_defaultTargetId)) {
        m_defaultTargetId = m_targets.isEmpty() ? QString() : m_targets.first().id;
    }

    emit changed();
}

bool ExportManager::loadConfig() {
    QFile file(m_configPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;

    const QJsonObject root = doc.object();
    m_defaultTargetId = root.value(QStringLiteral("defaultTarget")).toString();

    m_customTargets.clear();
    for (const auto &v : root.value(QStringLiteral("customTargets")).toArray()) {
        const QJsonObject obj = v.toObject();
        const QString id = obj.value(QStringLiteral("id")).toString();
        const QString cmd = obj.value(QStringLiteral("command")).toString();
        if (id.isEmpty() || cmd.isEmpty())
            continue;
        QStringList args;
        for (const auto &a : obj.value(QStringLiteral("args")).toArray())
            args.append(a.toString());
        if (args.isEmpty())
            args.append(QStringLiteral("%f"));
        m_customTargets.append(ExportTarget{
            id,
            obj.value(QStringLiteral("name")).toString(id),
            cmd,
            args,
            false,
        });
    }
    return true;
}

bool ExportManager::saveConfig() const {
    const QFileInfo info(m_configPath);
    if (!QDir().mkpath(info.absolutePath()))
        return false;

    QJsonArray customArr;
    for (const auto &t : m_customTargets) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), t.id);
        obj.insert(QStringLiteral("name"), t.name);
        obj.insert(QStringLiteral("command"), t.command);
        obj.insert(QStringLiteral("args"), QJsonArray::fromStringList(t.args));
        customArr.append(obj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("defaultTarget"), m_defaultTargetId);
    root.insert(QStringLiteral("customTargets"), customArr);

    QSaveFile file(m_configPath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

void ExportManager::setDefaultTargetId(const QString &id) {
    if (id == m_defaultTargetId)
        return;
    m_defaultTargetId = id;
    emit changed();
}

QVariantList ExportManager::targetsVariant() const {
    QVariantList list;
    list.reserve(m_targets.size());
    for (const auto &t : m_targets) {
        list.append(QVariantMap{
            {"id", t.id},
            {"name", t.name},
            {"command", t.command},
            {"available", t.available},
        });
    }
    return list;
}

const ExportTarget *ExportManager::findTarget(const QString &id) const {
    for (const auto &t : m_targets) {
        if (t.id == id)
            return &t;
    }
    return nullptr;
}

bool ExportManager::launchInTarget(const QString &filePath, const QString &targetId,
                                   QString *errorOut, bool dryRun) const {
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
        if (errorOut)
            *errorOut = tr("Exported file does not exist: %1").arg(filePath);
        return false;
    }

    const QString resolvedId = targetId.isEmpty() ? m_defaultTargetId : targetId;
    const ExportTarget *target = findTarget(resolvedId);
    if (!target) {
        if (errorOut)
            *errorOut = tr("No DAW or notation target available (%1). Configure ~/.config/omakord/config.json.").arg(resolvedId);
        return false;
    }

    QStringList finalArgs;
    bool substituted = false;
    for (const QString &arg : target->args) {
        if (arg.contains(QStringLiteral("%f"))) {
            QString replaced = arg;
            replaced.replace(QStringLiteral("%f"), filePath);
            finalArgs.append(replaced);
            substituted = true;
        } else {
            finalArgs.append(arg);
        }
    }
    if (!substituted)
        finalArgs.append(filePath);

    if (dryRun)
        return true;

    if (!QProcess::startDetached(target->command, finalArgs)) {
        if (errorOut)
            *errorOut = tr("Failed to launch %1 (%2).").arg(target->name, target->command);
        return false;
    }
    return true;
}

QUrl ExportManager::prepareDragUrl(const NoteModel &model, const QString &directory,
                                   const QString &baseName, QString *errorOut) const {
    const QString targetDir = directory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/omakord-drag")
        : directory;
    if (!QDir().mkpath(targetDir)) {
        if (errorOut)
            *errorOut = tr("Could not create drag export directory: %1").arg(targetDir);
        return {};
    }

    const QString safeBase = baseName.isEmpty() ? QStringLiteral("omakord-clip") : baseName;
    const QString outPath = QDir(targetDir).filePath(safeBase + QStringLiteral(".mid"));

    // Save atomically without mutating the source model's dirty flag.
    QSaveFile file(outPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut)
            *errorOut = tr("Could not open drag file %1: %2").arg(outPath, file.errorString());
        return {};
    }
    const QByteArray bytes = model.toMidiBytes();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        file.cancelWriting();
        if (errorOut)
            *errorOut = tr("Could not write drag MIDI file: %1").arg(outPath);
        return {};
    }
    return QUrl::fromLocalFile(outPath);
}
