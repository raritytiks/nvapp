#include "backend.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(NvappPlugin)

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    app.setApplicationName("nvapp");
    app.setOrganizationName("nvapp");
    app.setApplicationDisplayName("nvapp");
    app.setApplicationVersion(NVAPP_VERSION);
    app.setDesktopFileName("nvapp");
    app.setWindowIcon(QIcon(":/nvapp/icon.svg"));

    QCommandLineParser parser;
    parser.setApplicationDescription("Settings for NVIDIA graphics cards");
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption page("page", "Start with this page: home, graphics, display, "
                                          "performance, driver or settings.", "name", "home");
    parser.addOption(page);
    parser.process(app);

    QQmlApplicationEngine engine;
    registerBackend(engine);
    engine.setInitialProperties({{"page", parser.value(page)}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Nvapp", "Main");
    return app.exec();
}
