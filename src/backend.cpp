#include "backend.h"

#include "displays.h"
#include "driver.h"
#include "games.h"
#include "gpu.h"
#include "items.h"
#include "profiles.h"

#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>

void registerBackend(QQmlApplicationEngine &engine)
{
    // Inter if it is there. Adwaita Sans is made from it and comes with GNOME.
    QFont font;
    for (const char *family : {"Inter", "Inter Variable", "Adwaita Sans"}) {
        if (QFontDatabase::hasFamily(family)) {
            font.setFamily(family);
            break;
        }
    }
    font.setPixelSize(14);
    QGuiApplication::setFont(font);

    auto *gpu = new Gpu(&engine);
    constexpr const char *uri = "Nvapp.Backend";
    qmlRegisterSingletonInstance(uri, 1, 0, "Gpu", gpu);
    auto *profiles = new Profiles(gpu->computer(), &engine);
    auto *displays = new Displays(&engine);
    QObject::connect(displays, &Displays::changed, profiles,
                     [=] { profiles->setMainDisplay(displays->mainDisplay()); });
    qmlRegisterSingletonInstance(uri, 1, 0, "Profiles", profiles);
    auto *games = new Games(&engine);
    const auto shareOthers = [=] { profiles->setOtherPrograms(games->otherPrograms()); };
    QObject::connect(games, &Games::libraryChanged, profiles, shareOthers);
    shareOthers();
    qmlRegisterSingletonInstance(uri, 1, 0, "Games", games);
    qmlRegisterSingletonInstance(uri, 1, 0, "Displays", displays);
    qmlRegisterSingletonInstance(uri, 1, 0, "Driver", new Driver(gpu->driverVersion(), &engine));
    engine.addImageProvider("icon", new IconProvider);
}
