#pragma once

#include "ServiceUnit.h"

#include <QAbstractListModel>
#include <QVariantMap>
#include <QVector>

class ServiceModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)
    Q_PROPERTY(int toyCount READ toyCount NOTIFY countChanged)
    Q_PROPERTY(QString filterMode READ filterMode WRITE setFilterMode NOTIFY filterModeChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)

public:
    enum Roles {
        UnitNameRole = Qt::UserRole + 1,
        DisplayNameRole,
        DescriptionRole,
        LoadStateRole,
        ActiveStateRole,
        SubStateRole,
        UnitFileStateRole,
        FragmentPathRole,
        IconSourceRole,
        DesktopFileRole,
        IsToyRole,
        IsActiveRole,
        IsEnabledRole,
        HasUiRole
    };

    explicit ServiceModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int totalCount() const;
    int toyCount() const;

    QString filterMode() const;
    void setFilterMode(const QString &mode);

    QString searchQuery() const;
    void setSearchQuery(const QString &query);

    void setAllServices(const QVector<ServiceUnit> &services);

    Q_INVOKABLE QVariantMap get(int index) const;
    Q_INVOKABLE void toggleFilterMode();

    static QVector<ServiceUnit> filterAndSort(const QVector<ServiceUnit> &units,
                                              const QString &filterMode,
                                              const QString &searchQuery);

signals:
    void countChanged();
    void filterModeChanged();
    void searchQueryChanged();

private:
    void rebuildVisible();

    QVector<ServiceUnit> m_allUnits;
    QVector<ServiceUnit> m_visibleUnits;
    QString m_filterMode;
    QString m_searchQuery;
    int m_lastTotalCount = 0;
    int m_lastToyCount = 0;
};
