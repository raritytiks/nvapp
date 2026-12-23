#include "paths.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QStandardPaths>

namespace paths {

QString xdgConfig() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }
QString xdgData() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
QString xdgCache() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation); }
QString config() { return xdgConfig() + "/nvapp"; }

QString library(const QString &name)
{
    const QString app = QCoreApplication::applicationDirPath();
    for (const QString &directory : {app, app + "/../lib/nvapp", QStringLiteral(NVAPP_LIBDIR)}) {
        const QFileInfo file(directory + "/" + name);
        if (file.isFile())
            return file.canonicalFilePath();
    }
    return {};
}

} // namespace paths
