// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cmath>

namespace {

QStringList defaultPalette() {
    return {
        "#08090D", "#FF5555", "#50FA7B", "#FFD60A",
        "#61AFEF", "#C678DD", "#56B6C2", "#ABB2BF",
        "#2A2F3D", "#FF6E6E", "#69FF94", "#FFE66D",
        "#7BC3FF", "#D898EC", "#70D6E3", "#E6EDF3",
    };
}

QString matchColorInText(const QString &text, const QString &key) {
    const QRegularExpression expression(
        QStringLiteral(R"re(^\s*%1\s*=\s*["'](#[0-9a-fA-F]{6})["'])re").arg(QRegularExpression::escape(key)),
        QRegularExpression::MultilineOption);
    const auto match = expression.match(text);
    return match.hasMatch() ? match.captured(1) : QString();
}

} // namespace

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory),
      m_colors(defaultPalette()) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    // Corners follow Hyprland's effective rounding, which themes and personal
    // overrides can both set, so ask hyprctl rather than reading its config.
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl
              : directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")
                  ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0)
            return;
        if (value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
    });
    m_roundingPoll.setInterval(1000);
    connect(&m_roundingPoll, &QTimer::timeout, this, &Theme::refreshRounding);
    if (!m_hyprctl.isEmpty())
        m_roundingPoll.start();
    reload();
}

Theme::~Theme() {
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning)
        return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

QString Theme::readColorKey(const QString &path, const QString &key, const QString &fallback) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QString found = matchColorInText(QString::fromUtf8(file.readAll()), key);
        if (!found.isEmpty())
            return found;
    }
    return fallback;
}

QString Theme::readAccent(const QString &path) {
    return readColorKey(path, QStringLiteral("accent"), QStringLiteral("#FFD60A"));
}

QString Theme::readBackground(const QString &path) {
    return readColorKey(path, QStringLiteral("background"), QStringLiteral("#08090D"));
}

QString Theme::readForeground(const QString &path) {
    return readColorKey(path, QStringLiteral("foreground"), QStringLiteral("#E6EDF3"));
}

QStringList Theme::readPalette(const QString &path) {
    QStringList palette = defaultPalette();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return palette;

    const QString text = QString::fromUtf8(file.readAll());
    static const QStringList namedFallbacks = {
        QStringLiteral("dark_background"), QStringLiteral("red"), QStringLiteral("green"), QStringLiteral("yellow"),
        QStringLiteral("blue"), QStringLiteral("magenta"), QStringLiteral("cyan"), QStringLiteral("light_foreground"),
        QStringLiteral("muted"), QStringLiteral("bright_red"), QStringLiteral("bright_green"), QStringLiteral("bright_yellow"),
        QStringLiteral("bright_blue"), QStringLiteral("bright_magenta"), QStringLiteral("bright_cyan"), QStringLiteral("bright_foreground"),
    };

    for (int i = 0; i < 16; ++i) {
        QString value = matchColorInText(text, QStringLiteral("color%1").arg(i));
        if (value.isEmpty())
            value = matchColorInText(text, namedFallbacks.at(i));
        if (!value.isEmpty())
            palette[i] = value;
    }
    return palette;
}

QString Theme::color(int index) const {
    if (index < 0 || index >= m_colors.size())
        return m_foreground;
    return m_colors.at(index);
}

// Black or white, whichever reads on the accent (WCAG relative luminance).
QString Theme::accentForeground() const {
    const QColor c(m_accent);
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    const double luminance = .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
    return luminance > .179 ? QStringLiteral("black") : QStringLiteral("white");
}

QString Theme::surface() const {
    QColor bg(m_background);
    if (!bg.isValid())
        bg = QColor("#08090D");
    return bg.lighter(135).name(QColor::HexRgb);
}

QString Theme::border() const {
    QColor fg(m_foreground);
    QColor bg(m_background);
    if (!fg.isValid())
        fg = QColor("#E6EDF3");
    if (!bg.isValid())
        bg = QColor("#08090D");
    const int r = qRound(bg.red() * 0.82 + fg.red() * 0.18);
    const int g = qRound(bg.green() * 0.82 + fg.green() * 0.18);
    const int b = qRound(bg.blue() * 0.82 + fg.blue() * 0.18);
    return QColor(r, g, b).name(QColor::HexRgb);
}

void Theme::reload() {
    refreshRounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const QString colorsPath = m_directory + "/theme/colors.toml";
    const QString accent = readAccent(colorsPath);
    const QString background = readBackground(colorsPath);
    const QString foreground = readForeground(colorsPath);
    const QStringList palette = readPalette(colorsPath);

    if (accent != m_accent || background != m_background || foreground != m_foreground || palette != m_colors) {
        m_accent = accent;
        m_background = background;
        m_foreground = foreground;
        m_colors = palette;
        emit changed();
    }
}
