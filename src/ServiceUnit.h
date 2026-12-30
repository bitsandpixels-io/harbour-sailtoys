#pragma once

#include <QString>

struct ServiceUnit
{
    QString unitName;
    QString displayName;
    QString description;
    QString loadState;
    QString activeState;
    QString subState;
    QString unitFileState;
    QString fragmentPath;
    QString iconSource;
    bool isToy = false;

    bool isActive() const
    {
        return activeState == QLatin1String("active")
            || activeState == QLatin1String("activating")
            || activeState == QLatin1String("reloading");
    }

    bool isEnabled() const
    {
        return unitFileState == QLatin1String("enabled");
    }
};
