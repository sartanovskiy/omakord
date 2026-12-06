#pragma once

#include "filepicker.h"

#include <QHash>
#include <QVariantMap>

// Opens and saves files through org.freedesktop.portal.FileChooser over D-Bus
// instead of QFileDialog (Omacut pattern, MIT, David Heinemeier Hansson).
class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);

    void openFile(const QString &title, const QList<Filter> &filters,
                  std::function<void(const QString &)> callback) override;

    void saveFile(const QString &title, const QString &currentName,
                  const QList<Filter> &filters,
                  std::function<void(const QString &)> callback) override;

private slots:
    void onPortalResponse(uint response, const QVariantMap &results);

private:
    void sendRequest(const QString &method, const QString &title,
                     const QVariantMap &options,
                     std::function<void(const QString &)> callback);
    QVariant encodeFilters(const QList<Filter> &filters) const;

    QHash<QString, std::function<void(const QString &)>> m_pending;
    int m_tokenCounter = 0;
};
