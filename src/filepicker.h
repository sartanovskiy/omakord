#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

// Abstract file picker behind xdg-desktop-portal so tests can inject a fake
// picker without opening desktop dialogs.
class FilePicker : public QObject {
    Q_OBJECT

public:
    struct Filter {
        QString label;
        QStringList patterns;
    };

    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void openFile(const QString &title, const QList<Filter> &filters,
                          std::function<void(const QString &)> callback) = 0;

    virtual void saveFile(const QString &title, const QString &currentName,
                          const QList<Filter> &filters,
                          std::function<void(const QString &)> callback) = 0;
};
