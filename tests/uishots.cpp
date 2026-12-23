// Takes a picture of every page:  uishots <directory> [dark|light] [profile]
//   SHOT_SIZE=1320x840    size of the window
//   SHOT_SETTING=fxaa     also the open list of this setting
#include "../src/backend.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

Q_IMPORT_QML_PLUGIN(NvappPlugin)

static QQuickItem *findItem(QQuickItem *item, const QString &name)
{
    if (item->objectName() == name)
        return item;
    for (QQuickItem *child : item->childItems()) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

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
    if (const QStringList size = qEnvironmentVariable("SHOT_SIZE").split('x'); size.size() == 2)
        window->resize(size[0].toInt(), size[1].toInt());
    QTest::qWait(qEnvironmentVariableIntValue("SHOT_WAIT") ?: 1500);
    window->setProperty("profile", profile);
    for (const QString page : {"home", "graphics", "display", "performance", "driver", "settings"}) {
        window->setProperty("page", page);
        QTest::qWait(700);
        window->grabWindow().save(directory + "/" + theme + "-" + page + ".png");
    }
    if (const QByteArray key = qgetenv("SHOT_SETTING"); !key.isEmpty()) {
        // The list of one setting, also of a legacy one
        window->setProperty("page", "graphics");
        QTest::qWait(200);
        const auto find = [&](const QByteArray &name) { return findItem(window->contentItem(), name); };
        if (auto *legacy = find("legacy"))
            legacy->setProperty("checked", true);
        QTest::qWait(300);
        auto *list = find("select-" + key);
        if (!list)
            return 1;
        for (QQuickItem *item = list; item; item = item->parentItem()) {
            if (item->inherits("QQuickFlickable"))
                item->setProperty("contentY", std::min(list->mapToItem(item, QPointF()).y() - 200,
                                                       item->property("contentHeight").toReal() - item->height()));
        }
        QTest::qWait(200);
        QTest::mouseClick(window, Qt::LeftButton, {}, list->mapToScene(QPointF(80, 20)).toPoint());
        QTest::qWait(400);
        window->grabWindow().save(directory + "/" + theme + "-setting.png");
        return warnings ? 2 : 0;
    }
    // An open list, by clicking on it
    window->setProperty("page", "graphics");
    QTest::qWait(200);
    QTest::mouseClick(window, Qt::LeftButton, {}, {1080, qEnvironmentVariableIntValue("SHOT_CLICK") ?: 400});
    QTest::qWait(300);
    window->grabWindow().save(directory + "/" + theme + "-list.png");
    return warnings ? 2 : 0;
}
