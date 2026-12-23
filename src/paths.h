#pragma once
#include <QString>

namespace paths {
QString xdgConfig();                    // ~/.config
QString xdgData();                      // ~/.local/share
QString xdgCache();                     // ~/.cache
QString config();                       // ~/.config/nvapp
QString library(const QString &name);   // a file that belongs to the app, empty if missing
}
