#include "SnapSharePlugin.h"
#include "AppController.h"

#include <qqml.h>

void SnapSharePlugin::registerTypes(const char *uri)
{
    Q_ASSERT(QLatin1String(uri) == QLatin1String("harbour.sailtoys.snapshare"));
    qmlRegisterType<AppController>(uri, 1, 0, "SnapShareController");
}
