#include "ServiceModel.h"

#include <algorithm>

ServiceModel::ServiceModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_filterMode(QStringLiteral("toys"))
{
}

int ServiceModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return m_visibleUnits.size();
}

QVariant ServiceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleUnits.size()) {
        return QVariant();
    }

    const ServiceUnit &unit = m_visibleUnits.at(index.row());
    switch (role) {
    case UnitNameRole:
        return unit.unitName;
    case DisplayNameRole:
        return unit.displayName;
    case DescriptionRole:
        return unit.description;
    case LoadStateRole:
        return unit.loadState;
    case ActiveStateRole:
        return unit.activeState;
    case SubStateRole:
        return unit.subState;
    case UnitFileStateRole:
        return unit.unitFileState;
    case FragmentPathRole:
        return unit.fragmentPath;
    case IconSourceRole:
        return unit.iconSource;
    case UiPageRole:
        return unit.uiPage;
    case IsToyRole:
        return unit.isToy;
    case IsActiveRole:
        return unit.isActive();
    case IsEnabledRole:
        return unit.isEnabled();
    case HasUiRole:
        return unit.hasUi();
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> ServiceModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[UnitNameRole] = "unitName";
    roles[DisplayNameRole] = "displayName";
    roles[DescriptionRole] = "description";
    roles[LoadStateRole] = "loadState";
    roles[ActiveStateRole] = "activeState";
    roles[SubStateRole] = "subState";
    roles[UnitFileStateRole] = "unitFileState";
    roles[FragmentPathRole] = "fragmentPath";
    roles[IconSourceRole] = "iconSource";
    roles[UiPageRole] = "uiPage";
    roles[IsToyRole] = "isToy";
    roles[IsActiveRole] = "isActive";
    roles[IsEnabledRole] = "isEnabled";
    roles[HasUiRole] = "hasUi";
    return roles;
}

int ServiceModel::totalCount() const
{
    return m_allUnits.size();
}

int ServiceModel::toyCount() const
{
    int count = 0;
    for (const ServiceUnit &unit : m_allUnits) {
        if (unit.isToy) {
            ++count;
        }
    }
    return count;
}

int ServiceModel::runningToyCount() const
{
    int count = 0;
    for (const ServiceUnit &unit : m_allUnits) {
        if (unit.isToy && unit.isActive()) {
            ++count;
        }
    }
    return count;
}

int ServiceModel::errorToyCount() const
{
    int count = 0;
    for (const ServiceUnit &unit : m_allUnits) {
        if (unit.isToy && unit.isError()) {
            ++count;
        }
    }
    return count;
}

QString ServiceModel::filterMode() const
{
    return m_filterMode;
}

void ServiceModel::setFilterMode(const QString &mode)
{
    const QString normalized = (mode == QLatin1String("toys"))
        ? QStringLiteral("toys")
        : QStringLiteral("all");
    if (m_filterMode == normalized) {
        return;
    }
    m_filterMode = normalized;
    emit filterModeChanged();
    rebuildVisible();
}

QString ServiceModel::searchQuery() const
{
    return m_searchQuery;
}

void ServiceModel::setSearchQuery(const QString &query)
{
    if (m_searchQuery == query) {
        return;
    }
    m_searchQuery = query;
    emit searchQueryChanged();
    rebuildVisible();
}

void ServiceModel::setAllServices(const QVector<ServiceUnit> &services)
{
    m_allUnits = services;
    rebuildVisible();
}

QVariantMap ServiceModel::get(int index) const
{
    QVariantMap map;
    if (index < 0 || index >= m_visibleUnits.size()) {
        return map;
    }
    const ServiceUnit &u = m_visibleUnits.at(index);
    map.insert(QStringLiteral("unitName"), u.unitName);
    map.insert(QStringLiteral("displayName"), u.displayName);
    map.insert(QStringLiteral("description"), u.description);
    map.insert(QStringLiteral("loadState"), u.loadState);
    map.insert(QStringLiteral("activeState"), u.activeState);
    map.insert(QStringLiteral("subState"), u.subState);
    map.insert(QStringLiteral("unitFileState"), u.unitFileState);
    map.insert(QStringLiteral("fragmentPath"), u.fragmentPath);
    map.insert(QStringLiteral("iconSource"), u.iconSource);
    map.insert(QStringLiteral("uiPage"), u.uiPage);
    map.insert(QStringLiteral("isToy"), u.isToy);
    map.insert(QStringLiteral("isActive"), u.isActive());
    map.insert(QStringLiteral("isEnabled"), u.isEnabled());
    map.insert(QStringLiteral("hasUi"), u.hasUi());
    return map;
}

void ServiceModel::toggleFilterMode()
{
    setFilterMode(m_filterMode == QLatin1String("toys")
                  ? QStringLiteral("all")
                  : QStringLiteral("toys"));
}

QVector<ServiceUnit> ServiceModel::filterAndSort(const QVector<ServiceUnit> &units,
                                                 const QString &filterMode,
                                                 const QString &searchQuery)
{
    Q_UNUSED(filterMode);
    const QString needle = searchQuery.trimmed();

    QVector<ServiceUnit> out;
    out.reserve(units.size());
    for (const ServiceUnit &u : units) {
        if (!u.isToy) {
            continue;
        }
        if (!needle.isEmpty()) {
            const bool matched = u.unitName.contains(needle, Qt::CaseInsensitive)
                || u.displayName.contains(needle, Qt::CaseInsensitive)
                || u.description.contains(needle, Qt::CaseInsensitive);
            if (!matched) {
                continue;
            }
        }
        out.append(u);
    }

    std::stable_sort(out.begin(), out.end(), [](const ServiceUnit &a, const ServiceUnit &b) {
        const int cmp = QString::compare(a.displayName, b.displayName, Qt::CaseInsensitive);
        if (cmp != 0) {
            return cmp < 0;
        }
        return QString::compare(a.unitName, b.unitName, Qt::CaseInsensitive) < 0;
    });

    return out;
}

void ServiceModel::rebuildVisible()
{
    const QVector<ServiceUnit> nextVisible = filterAndSort(m_allUnits, m_filterMode, m_searchQuery);
    const int prevVisibleCount = m_visibleUnits.size();

    bool sameOrderAndIds = (nextVisible.size() == m_visibleUnits.size());
    if (sameOrderAndIds) {
        for (int i = 0; i < nextVisible.size(); ++i) {
            if (nextVisible.at(i).unitName != m_visibleUnits.at(i).unitName) {
                sameOrderAndIds = false;
                break;
            }
        }
    }

    if (sameOrderAndIds) {
        for (int row = 0; row < nextVisible.size(); ++row) {
            if (m_visibleUnits.at(row) != nextVisible.at(row)) {
                m_visibleUnits[row] = nextVisible.at(row);
                const QModelIndex idx = index(row);
                emit dataChanged(idx, idx);
            }
        }
    } else {
        beginResetModel();
        m_visibleUnits = nextVisible;
        endResetModel();
    }

    const int nextTotal = totalCount();
    const int nextToy = toyCount();
    const int nextRunning = runningToyCount();
    const int nextError = errorToyCount();
    const bool countsChanged = (prevVisibleCount != m_visibleUnits.size()
        || m_lastTotalCount != nextTotal
        || m_lastToyCount != nextToy);
    const bool toyStatsChanged = (m_lastToyCount != nextToy
        || m_lastRunningToyCount != nextRunning
        || m_lastErrorToyCount != nextError);

    if (countsChanged) {
        m_lastTotalCount = nextTotal;
        m_lastToyCount = nextToy;
        emit countChanged();
    }
    if (toyStatsChanged) {
        m_lastRunningToyCount = nextRunning;
        m_lastErrorToyCount = nextError;
        emit statsChanged();
    }
}
