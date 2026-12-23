// Takes a picture of every page:  uishots <directory> [dark|light] [profile]
#include "../src/backend.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>
#include <QQuickWindow>
#include <QTest>

Q_IMPORT_QML_PLUGIN(NvappPlugin)

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    app.setApplicationName("nvapp");
    app.setOrganizationName("nvapp");
    app.setApplicationVersion(NVAPP_VERSION);
    const QString directory = app.arguments().value(1, ".");
    const QString theme = app.arguments().value(2, "dark");
    const QString profile = app.arguments().value(3, "global");
    QDir().mkpath(directory);

    int warnings = 0;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, [&](const auto &list) { warnings += int(list.size()); });
    registerBackend(engine);
    engine.loadFromModule("Nvapp", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    engine.singletonInstance<QObject *>("Nvapp", "Theme")->setProperty("choice", theme);
    QTest::qWait(qEnvironmentVariableIntValue("SHOT_WAIT") ?: 1500);
    window->setProperty("profile", profile);
    for (const QString page : {"home", "graphics", "display", "performance", "driver", "settings"}) {
        window->setProperty("page", page);
        QTest::qWait(700);
        window->grabWindow().save(directory + "/" + theme + "-" + page + ".png");
    }
    // An open list, by clicking on it
    window->setProperty("page", "graphics");
    QTest::qWait(200);
    QTest::mouseClick(window, Qt::LeftButton, {}, {1080, qEnvironmentVariableIntValue("SHOT_CLICK") ?: 400});
    QTest::qWait(300);
    window->grabWindow().save(directory + "/" + theme + "-list.png");
    return warnings ? 2 : 0;
}
