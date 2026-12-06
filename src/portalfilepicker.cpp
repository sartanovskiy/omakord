// Portal file picker pattern follows Omacut (MIT, David Heinemeier Hansson).
#include "portalfilepicker.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QMetaType>
#include <QUrl>

namespace {

struct PortalFilterPattern {
    uint type = 0; // 0 = glob pattern
    QString pattern;
};

struct PortalFilter {
    QString label;
    QList<PortalFilterPattern> patterns;
};

} // namespace

Q_DECLARE_METATYPE(PortalFilterPattern)
Q_DECLARE_METATYPE(PortalFilter)
Q_DECLARE_METATYPE(QList<PortalFilter>)

static QDBusArgument &operator<<(QDBusArgument &arg, const PortalFilterPattern &p) {
    arg.beginStructure();
    arg << p.type << p.pattern;
    arg.endStructure();
    return arg;
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, PortalFilterPattern &p) {
    arg.beginStructure();
    arg >> p.type >> p.pattern;
    arg.endStructure();
    return arg;
}

static QDBusArgument &operator<<(QDBusArgument &arg, const PortalFilter &f) {
    arg.beginStructure();
    arg << f.label << f.patterns;
    arg.endStructure();
    return arg;
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, PortalFilter &f) {
    arg.beginStructure();
    arg >> f.label >> f.patterns;
    arg.endStructure();
    return arg;
}

PortalFilePicker::PortalFilePicker(QObject *parent) : FilePicker(parent) {
    static const bool registered = [] {
        qDBusRegisterMetaType<PortalFilterPattern>();
        qDBusRegisterMetaType<QList<PortalFilterPattern>>();
        qDBusRegisterMetaType<PortalFilter>();
        qDBusRegisterMetaType<QList<PortalFilter>>();
        return true;
    }();
    Q_UNUSED(registered);
}

QVariant PortalFilePicker::encodeFilters(const QList<Filter> &filters) const {
    QList<PortalFilter> encoded;
    encoded.reserve(filters.size());
    for (const auto &f : filters) {
        PortalFilter pf;
        pf.label = f.label;
        for (const auto &pat : f.patterns) {
            pf.patterns.append(PortalFilterPattern{0u, pat});
        }
        encoded.append(pf);
    }
    return QVariant::fromValue(encoded);
}

void PortalFilePicker::openFile(const QString &title, const QList<Filter> &filters,
                                std::function<void(const QString &)> callback) {
    QVariantMap options;
    options.insert(QStringLiteral("modal"), true);
    if (!filters.isEmpty())
        options.insert(QStringLiteral("filters"), encodeFilters(filters));
    sendRequest(QStringLiteral("OpenFile"), title, options, std::move(callback));
}

void PortalFilePicker::saveFile(const QString &title, const QString &currentName,
                                const QList<Filter> &filters,
                                std::function<void(const QString &)> callback) {
    QVariantMap options;
    options.insert(QStringLiteral("modal"), true);
    if (!currentName.isEmpty())
        options.insert(QStringLiteral("current_name"), currentName);
    if (!filters.isEmpty())
        options.insert(QStringLiteral("filters"), encodeFilters(filters));
    sendRequest(QStringLiteral("SaveFile"), title, options, std::move(callback));
}

void PortalFilePicker::sendRequest(const QString &method, const QString &title,
                                   const QVariantMap &options,
                                   std::function<void(const QString &)> callback) {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        if (callback)
            callback({});
        return;
    }

    const QString token = QStringLiteral("omakord_%1_%2")
                              .arg(QCoreApplication::applicationPid())
                              .arg(++m_tokenCounter);
    QVariantMap opts = options;
    opts.insert(QStringLiteral("handle_token"), token);

    // Pre-subscribe to the expected portal request path to avoid missing fast
    // responses before the async call reply arrives.
    QString senderName = bus.baseService();
    senderName.remove(0, 1);
    senderName.replace('.', '_');
    const QString expectedPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2")
                                     .arg(senderName, token);

    m_pending.insert(expectedPath, callback);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                expectedPath,
                QStringLiteral("org.freedesktop.portal.Request"),
                QStringLiteral("Response"),
                this,
                SLOT(onPortalResponse(uint,QVariantMap)));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"),
        method);
    msg << QString() << title << opts;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, expectedPath, callback]() {
        watcher->deleteLater();
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            auto busConn = QDBusConnection::sessionBus();
            busConn.disconnect(QStringLiteral("org.freedesktop.portal.Desktop"),
                               expectedPath,
                               QStringLiteral("org.freedesktop.portal.Request"),
                               QStringLiteral("Response"),
                               this,
                               SLOT(onPortalResponse(uint,QVariantMap)));
            if (m_pending.remove(expectedPath) > 0 && callback)
                callback({});
            return;
        }
        const QString actualPath = reply.value().path();
        if (actualPath != expectedPath && m_pending.contains(expectedPath)) {
            auto cb = m_pending.take(expectedPath);
            m_pending.insert(actualPath, cb);
            QDBusConnection::sessionBus().connect(
                QStringLiteral("org.freedesktop.portal.Desktop"),
                actualPath,
                QStringLiteral("org.freedesktop.portal.Request"),
                QStringLiteral("Response"),
                this,
                SLOT(onPortalResponse(uint,QVariantMap)));
        }
    });
}

void PortalFilePicker::onPortalResponse(uint response, const QVariantMap &results) {
    // Identify which request object emitted this signal via message().path().
    QString matchedPath;
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it) {
        matchedPath = it.key();
        break;
    }
    if (matchedPath.isEmpty())
        return;

    auto callback = m_pending.take(matchedPath);
    QDBusConnection::sessionBus().disconnect(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        matchedPath,
        QStringLiteral("org.freedesktop.portal.Request"),
        QStringLiteral("Response"),
        this,
        SLOT(onPortalResponse(uint,QVariantMap)));

    if (!callback)
        return;

    if (response != 0) {
        callback({});
        return;
    }

    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (uris.isEmpty()) {
        callback({});
        return;
    }
    callback(QUrl(uris.first()).toLocalFile());
}
