#pragma once

#include "notemodel.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

struct ExportTarget {
    QString id;
    QString name;
    QString command;
    QStringList args;
    bool available = false;
};

class ExportManager : public QObject {
    Q_OBJECT

public:
    explicit ExportManager(const QString &configPath = {},
                           const QStringList &searchPaths = {},
                           QObject *parent = nullptr);

    void refreshTargets();
    bool loadConfig();
    bool saveConfig() const;

    QString configPath() const { return m_configPath; }
    QString defaultTargetId() const { return m_defaultTargetId; }
    void setDefaultTargetId(const QString &id);

    QList<ExportTarget> detectedTargets() const { return m_targets; }
    QVariantList targetsVariant() const;

    bool launchInTarget(const QString &filePath, const QString &targetId = {},
                        QString *errorOut = nullptr, bool dryRun = false) const;

    QUrl prepareDragUrl(const NoteModel &model, const QString &directory = {},
                        const QString &baseName = QStringLiteral("omakord-clip"),
                        QString *errorOut = nullptr) const;

signals:
    void changed();

private:
    QString findBinary(const QStringList &names) const;
    const ExportTarget *findTarget(const QString &id) const;

    QString m_configPath;
    QStringList m_searchPaths;
    QString m_defaultTargetId;
    QList<ExportTarget> m_customTargets;
    QList<ExportTarget> m_targets;
};
