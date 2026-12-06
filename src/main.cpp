// Omakord — open-source Linux/Omarchy desktop music workbench.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTextStream>
#include <QUrl>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool isHeadlessCliCommand(int argc, char *argv[]) {
    if (argc < 2)
        return false;
    const QString first = QString::fromLocal8Bit(argv[1]);
    return first == QLatin1String("--help")
        || first == QLatin1String("-h")
        || first == QLatin1String("help")
        || first == QLatin1String("--version")
        || first == QLatin1String("-v")
        || first == QLatin1String("status")
        || first == QLatin1String("transcribe")
        || first == QLatin1String("chords")
        || first == QLatin1String("export")
        || first == QLatin1String("setup");
}

} // namespace

int main(int argc, char *argv[]) {
    const bool headless = isHeadlessCliCommand(argc, argv);
    if (headless) {
        // Headless CLI runs without a Wayland/X11 display.
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("omakord"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setDesktopFileName(QStringLiteral("omakord"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("omakord")));

    if (headless) {
        QStringList args;
        for (int i = 1; i < argc; ++i)
            args.append(QString::fromLocal8Bit(argv[i]));
        const CliResult res = runCli(args);
        if (!res.stdoutText.isEmpty()) {
            QTextStream out(stdout);
            out << res.stdoutText;
            out.flush();
        }
        if (!res.stderrText.isEmpty()) {
            QTextStream err(stderr);
            err << res.stderrText;
            err.flush();
        }
        return res.exitCode;
    }

    QQuickStyle::setStyle(QStringLiteral("Material"));

    // Installed before anything is translated so every qsTr() binding updates
    // live when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    // Support both `omakord open <file>` and `omakord <file>`.
    QString fileToOpen;
    if (argc >= 3 && QString::fromLocal8Bit(argv[1]) == QLatin1String("open")) {
        fileToOpen = QString::fromLocal8Bit(argv[2]);
    } else if (argc >= 2 && QString::fromLocal8Bit(argv[1]) != QLatin1String("open")) {
        fileToOpen = QString::fromLocal8Bit(argv[1]);
    }
    if (!fileToOpen.isEmpty())
        backend.openFile(fileToOpen);

    backend.checkWorkerStatus();
    return app.exec();
}
