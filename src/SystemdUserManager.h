#pragma once

#include "ServiceModel.h"
#include "ServiceUnit.h"

#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

class SystemdUserManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(ServiceModel *serviceModel READ serviceModel CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

public:
    explicit SystemdUserManager(QObject *parent = nullptr);

    ServiceModel *serviceModel() const;
    bool busy() const;
    QString lastError() const;
    QString statusMessage() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool startService(const QString &unitName);
    Q_INVOKABLE bool stopService(const QString &unitName);
    Q_INVOKABLE bool restartService(const QString &unitName);
    Q_INVOKABLE bool setServiceEnabled(const QString &unitName, bool enabled);
    Q_INVOKABLE QVariantMap getUnitDetails(const QString &unitName);
    Q_INVOKABLE QString getJournalLogs(const QString &unitName, int maxLines = 80);

    // Pure static parsing & classification helpers (deterministically unit-testable)
    static QString formatDisplayName(const QString &unitName);
    static QVector<ServiceUnit> parseListUnitsOutput(const QString &output);
    static QMap<QString, QString> parseListUnitFilesOutput(const QString &output);
    static QVector<ServiceUnit> mergeUnits(const QVector<ServiceUnit> &loadedUnits,
                                           const QMap<QString, QString> &unitFiles);
    static QVariantMap parseShowOutput(const QString &output);
    static QStringList iconCandidatesForUnit(const QString &unitName);
    static bool isToyUnit(const QString &unitName,
                          const QString &unitFileContent = QString(),
                          const QStringList &installedIcons = QStringList());
    static QString resolveUnitIcon(const QString &unitName,
                                   bool isToy,
                                   const QStringList &installedIcons = QStringList(),
                                   const QString &iconDir = QStringLiteral("/usr/share/icons/hicolor/128x128/apps"));
    static QString cleanJournalOutput(const QString &rawOutput);

signals:
    void busyChanged();
    void lastErrorChanged();
    void statusMessageChanged();
    void refreshCompleted();
    void serviceActionCompleted(const QString &unitName,
                                const QString &action,
                                bool success,
                                const QString &message);

private:
    struct CommandResult {
        int exitCode = -1;
        QString stdOut;
        QString stdErr;
        bool timedOut = false;
        bool started = false;
    };

    CommandResult runCommand(const QString &program,
                             const QStringList &args,
                             int timeoutMs = 8000) const;
    bool runUnitControlAction(const QString &unitName,
                              const QString &action,
                              const QStringList &args);
    void setBusy(bool busy);
    void setLastError(const QString &error);
    void setStatusMessage(const QString &message);

    static QStringList scanInstalledAppIcons(const QString &iconDir);
    static QString findUnitFilePath(const QString &unitName);
    static QString readUnitFileText(const QString &path);
    static QString extractDescriptionFromUnitFile(const QString &content);

    ServiceModel *m_model;
    bool m_busy = false;
    QString m_lastError;
    QString m_statusMessage;
};
