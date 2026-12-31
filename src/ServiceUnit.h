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
    QString uiPage;
    bool isToy = false;

    bool isActive() const
    {
        return activeState == QLatin1String("active")
            || activeState == QLatin1String("activating")
            || activeState == QLatin1String("reloading");
    }

    bool isError() const
    {
        return activeState == QLatin1String("failed")
            || loadState == QLatin1String("error");
    }

    bool isEnabled() const
    {
        return unitFileState == QLatin1String("enabled");
    }

    bool hasUi() const
    {
        return !uiPage.isEmpty();
    }

    bool operator==(const ServiceUnit &other) const
    {
        return unitName == other.unitName
            && displayName == other.displayName
            && description == other.description
            && loadState == other.loadState
            && activeState == other.activeState
            && subState == other.subState
            && unitFileState == other.unitFileState
            && fragmentPath == other.fragmentPath
            && iconSource == other.iconSource
            && uiPage == other.uiPage
            && isToy == other.isToy;
    }

    bool operator!=(const ServiceUnit &other) const
    {
        return !(*this == other);
    }
};
