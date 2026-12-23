#include "backend.h"
#include "displays.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(NvappPlugin)

int main(int argc, char **argv)
{
    // At login. Needs no window, and must not wait for the desktop.
    if (argc == 2 && !qstrcmp(argv[1], "--restore-vibrance")) {
        Displays::restoreVibrance();
        return 0;
    }

    // The file dialog is a widget, QGuiApplication is not enough for it
    QApplication app(argc, argv);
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
