#include "app/application.h"
#include "catalog/catalogdata.h"
#include "development/simulator.h"
#include "diagnosticlog.h"

#include <QCommandLineParser>
#include <QDir>
#include <QDirIterator>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

#include <cstdio>
#include <memory>
#include <utility>

namespace
{
void diagnostic(const QString &message, const QString &level = "INFO")
{
    DiagnosticLog::instance().record(level, "app", message);
    const auto bytes = message.toUtf8();
    std::fprintf(stderr, "%s\n", bytes.constData());
}

bool configureRendering(int argc, char **argv)
{
    bool headless = false;
    for (int i = 1; i < argc; ++i) {
        headless |= QByteArray(argv[i]) == "--headless";
    }
    if (headless) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_QUICK_BACKEND", "software");
    }
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

    return headless;
}

void configureParser(QCommandLineParser &parser)
{
    parser.setApplicationDescription("A guided Kindle setup, with a Qt Quick desktop simulator.");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions(
        {{"simulator", "Use deterministic sample Kindle state; no device writes."},
         {"headless", "Render offscreen using the simulator."},
         {"watch", "Reload local QML on edits and accept JSON commands on stdin."},
         {"screenshot", "Save a PNG after rendering; refresh it with --watch.", "path"},
         {"scenario",
          "Preview language, empty, normal, supported, unsupported, newer, prepare, unlock, setup, "
          "tools, or done.",
          "name"},
         {"page",
          "Preview a wizard page: language, device, prepare, unlock, setup, tools, or done.",
          "id"},
         {"port", "Enable the loopback HTTP API; 0 chooses an available port.", "number"},
         {"language", "Use the specified language code and skip language selection.", "code"},
         {"userstore",
          "Read a local Kindle userstore fixture instead of mounted volumes.",
          "path"}});
}

void loadFonts()
{
    for (const auto &font : {"Inter-Regular.ttf", "Inter-Medium.ttf", "Inter-SemiBold.ttf"}) {
        if (QFontDatabase::addApplicationFont(":/qt/qml/Oxygen/assets/fonts/" +
                                              QString::fromLatin1(font)) < 0) {
            diagnostic("Could not load bundled font: " + QString::fromLatin1(font));
        }
    }
    QGuiApplication::setFont(QFont(QStringLiteral("Inter")));
}

struct LaunchOptions {
    bool headless = false;
    bool watch = false;
    bool http = false;
    quint16 port = 0;
    QString capturePath;

    bool singleCapture() const { return headless && !capturePath.isEmpty() && !watch && !http; }
};

// Owns the QML engine, simulator and reload/capture callbacks for one app run.
class DesktopSession : public QObject
{
  public:
    DesktopSession(Application &app, LaunchOptions options, bool captureNeedsRecipes)
        : m_app(app), m_options(std::move(options)), m_simulator(app, m_window),
          m_waitForRecipeCapture(captureNeedsRecipes)
    {
        m_reloadTimer.setSingleShot(true);
        m_reloadTimer.setInterval(120);
    }

    bool start()
    {
        if (!loadWindow() || !startTransport()) {
            return false;
        }
        if (m_options.watch) {
            startWatching();
        }
        if (m_options.singleCapture()) {
            if (m_waitForRecipeCapture) {
                connect(m_app.catalogs(),
                        &CatalogData::ready,
                        m_window.data(),
                        &QWindow::requestUpdate);
            }
            QTimer::singleShot(15000, this, [] {
                diagnostic("Screenshot failed: no frame was rendered.", "ERROR");
                QCoreApplication::exit(1);
            });
        }
        return true;
    }

  private:
    void capture()
    {
        const auto error = m_simulator.saveScreenshot(m_options.capturePath);
        if (!error.isEmpty()) {
            diagnostic("Screenshot failed: " + error, "ERROR");
            if (m_options.singleCapture()) {
                QCoreApplication::exit(1);
            }
            return;
        }
        diagnostic("Screenshot saved: " + m_options.capturePath);
        if (m_options.singleCapture()) {
            QCoreApplication::quit();
        }
    }

    bool loadWindow()
    {
        auto nextEngine = std::make_unique<QQmlApplicationEngine>();
        nextEngine->rootContext()->setContextProperty("oxygen", &m_app);
        QObject::connect(m_app.preferences(),
                         &Preferences::languageChanged,
                         nextEngine.get(),
                         &QQmlApplicationEngine::retranslate);
        if (m_options.watch) {
            nextEngine->load(QUrl::fromLocalFile(m_qmlDirectory + "/Main.qml"));
        } else {
            nextEngine->loadFromModule("Oxygen", "Main");
        }
        auto *nextWindow = qobject_cast<QQuickWindow *>(nextEngine->rootObjects().value(0));
        if (!nextWindow) {
            diagnostic("The QML root must be a window.", "ERROR");
            return false;
        }
        if (m_window) {
            nextWindow->setGeometry(m_window->geometry());
        }
        m_window = nextWindow;
        m_engine = std::move(nextEngine);
        if (!m_options.capturePath.isEmpty()) {
            m_capturePending = true;
            QObject::connect(
                nextWindow,
                &QQuickWindow::frameSwapped,
                this,
                [this, nextWindow] {
                    if (m_window == nextWindow && m_capturePending &&
                        (!m_waitForRecipeCapture || CatalogData::available())) {
                        m_capturePending = false;
                        capture();
                    }
                },
                Qt::QueuedConnection);
        }
        nextWindow->requestUpdate();
        return true;
    }

    bool startTransport()
    {
        QString error;
        if (m_options.http) {
            if (!m_simulator.listen(m_options.port, &error)) {
                diagnostic("Simulator API failed: " + error, "ERROR");
                return false;
            }
            diagnostic(QString("Simulator API: http://127.0.0.1:%1").arg(SimulatorServer::port()));
        }
        const bool useConsole =
            m_options.watch || (m_options.headless && !m_options.singleCapture());
        if (useConsole && !m_simulator.startConsole(&error)) {
            diagnostic(error);
            return m_options.http;
        }
        return true;
    }

    void watchSources()
    {
        QStringList paths{m_qmlDirectory};
        QDirIterator files(
            m_qmlDirectory, {"*.qml", "*.js", "qmldir"}, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            paths.append(files.next());
        }
        for (const auto &path : paths) {
            if (!m_watcher.files().contains(path) && !m_watcher.directories().contains(path)) {
                m_watcher.addPath(path);
            }
        }
    }

    void startWatching()
    {
        watchSources();
        const auto reload = [this] {
            m_reloadTimer.start();
        };
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, reload);
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, reload);
        QObject::connect(&m_reloadTimer, &QTimer::timeout, this, [this] {
            watchSources();
            if (loadWindow()) {
                diagnostic("QML reloaded.");
            }
        });
        QObject::connect(&m_app, &Application::changed, this, [this] {
            if (!m_options.capturePath.isEmpty() && m_window) {
                m_capturePending = true;
                m_window->requestUpdate();
            }
        });
    }

    Application &m_app;
    const LaunchOptions m_options;
    const QString m_qmlDirectory = QString::fromUtf8(OXYGEN_QML_DIR);
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QPointer<QQuickWindow> m_window;
    SimulatorServer m_simulator;
    const bool m_waitForRecipeCapture;
    bool m_capturePending = false;
    QFileSystemWatcher m_watcher;
    QTimer m_reloadTimer;
};

int runDesktop(const QCommandLineParser &parser, bool simulated, const LaunchOptions &options)
{
    Preferences preferences(!simulated);
    if (parser.isSet("language") && !preferences.setLanguage(parser.value("language"))) {
        diagnostic("Unknown or unavailable language: " + parser.value("language"));
        return 2;
    }
    loadFonts();

    Application app(simulated, preferences);
    auto *catalogs = app.catalogs();
    // Only previews of specific setup instructions depend on the remote device recipes.
    const bool previewNeedsRecipes =
        parser.value("scenario") == "complete" ||
        OperationStage::indexOf(parser.value("scenario")) > OperationStage::Device ||
        OperationStage::indexOf(parser.value("page")) > OperationStage::Device;
    const bool captureNeedsRecipes = previewNeedsRecipes && options.singleCapture();
    QObject::connect(catalogs, &CatalogData::changed, &app, [catalogs, captureNeedsRecipes] {
        if (catalogs->error().isEmpty()) {
            return;
        }
        diagnostic(catalogs->error(), "WARN");
        if (captureNeedsRecipes) {
            QCoreApplication::exit(2);
        }
    });
    const auto preparePreview = [&] {
        const auto error = configurePreview(app, parser);
        if (!error.isEmpty()) {
            diagnostic(error);
        }
        return error.isEmpty();
    };
    if (previewNeedsRecipes) {
        QObject::connect(catalogs, &CatalogData::ready, &app, [&] {
            if (!preparePreview()) {
                QCoreApplication::exit(2);
            }
        });
    } else if (!preparePreview()) {
        return 2;
    }

    DesktopSession desktop(app, options, captureNeedsRecipes);
    if (!desktop.start()) {
        return 1;
    }
    catalogs->refresh();
    return QGuiApplication::exec();
}
} // namespace

int main(int argc, char **argv)
{
    const bool headless = configureRendering(argc, argv);
    QGuiApplication application(argc, argv);
    QCoreApplication::setApplicationName("Oxygen");
    QCoreApplication::setApplicationVersion(QStringLiteral(OXYGEN_VERSION));
    QCoreApplication::setOrganizationName("Oxygen");
#ifdef Q_OS_LINUX
    QGuiApplication::setDesktopFileName("oxygen");
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/packaging/linux/oxygen.svg")));
#endif
    QQuickStyle::setStyle("Basic");

    QCommandLineParser parser;
    configureParser(parser);
    parser.process(application);
    if (!parser.positionalArguments().isEmpty()) {
        diagnostic("Unexpected positional argument. Use --help for available options.");
        return 2;
    }

    const bool watch = parser.isSet("watch");
    if (watch) {
        qputenv("QML_DISABLE_DISK_CACHE", "1");
    }
    const bool http = parser.isSet("port");
    const bool simulated = headless || watch || http || parser.isSet("simulator") ||
                           parser.isSet("scenario") || parser.isSet("page") ||
                           parser.isSet("userstore");
    DiagnosticLog::instance().initialize(!simulated);
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &application, [] {
        DiagnosticLog::instance().record("INFO", "app", "Session ended");
    });
    const QString capturePath = parser.value("screenshot");
    if (parser.isSet("screenshot") && capturePath.isEmpty()) {
        diagnostic("--screenshot requires a nonempty output path.");
        return 2;
    }
    bool validPort = false;
    const int port = http ? parser.value("port").toInt(&validPort) : 0;
    if (http && (!validPort || port < 0 || port > 65535)) {
        diagnostic("--port must be an integer between 0 and 65535.");
        return 2;
    }
    return runDesktop(parser, simulated, {headless, watch, http, quint16(port), capturePath});
}
