#include "SystemdUserManager.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <memory>
#include <unistd.h>

namespace {

const QLatin1String kSystemdService("org.freedesktop.systemd1");
const QLatin1String kSystemdManagerPath("/org/freedesktop/systemd1");
const QLatin1String kSystemdManagerInterface("org.freedesktop.systemd1.Manager");
const QLatin1String kSystemdUnitInterface("org.freedesktop.systemd1.Unit");
const QLatin1String kSystemdServiceInterface("org.freedesktop.systemd1.Service");
const QLatin1String kDBusPropertiesInterface("org.freedesktop.DBus.Properties");
const QLatin1String kIconDir("/usr/share/icons/hicolor/128x128/apps");

QString normalizedIconBase(const QString &fileName)
{
    QString base = QFileInfo(fileName).fileName();
    if (base.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
        base.chop(4);
    }
    return base;
}

QString formatExecStartValue(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (!trimmed.startsWith(QLatin1Char('{'))) {
        return trimmed;
    }

    // systemd `show` prints ExecStart as:
    // { path=/usr/bin/foo ; argv[]=/usr/bin/foo --arg ; ignore_errors=no ; ... }
    const QRegularExpression argvRe(QStringLiteral("argv\\[\\]=([^;}\\n]+)"));
    const QRegularExpressionMatch argvMatch = argvRe.match(trimmed);
    if (argvMatch.hasMatch()) {
        return argvMatch.captured(1).trimmed();
    }

    const QRegularExpression pathRe(QStringLiteral("path=([^;}\\n]+)"));
    const QRegularExpressionMatch pathMatch = pathRe.match(trimmed);
    if (pathMatch.hasMatch()) {
        return pathMatch.captured(1).trimmed();
    }

    return trimmed;
}

QString formatTimestampVariant(const QVariant &value)
{
    if (!value.isValid()) {
        return QString();
    }
    if (value.type() == QVariant::String) {
        return value.toString();
    }
    bool ok = false;
    const quint64 usec = value.toULongLong(&ok);
    if (!ok || usec == 0) {
        return QString();
    }
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(usec / 1000));
    return dt.isValid()
        ? dt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
        : QString();
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitInfo &unit)
{
    argument.beginStructure();
    argument << unit.id
             << unit.description
             << unit.loadState
             << unit.activeState
             << unit.subState
             << unit.following
             << unit.unitPath
             << unit.jobId
             << unit.jobType
             << unit.jobPath;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitInfo &unit)
{
    argument.beginStructure();
    argument >> unit.id
             >> unit.description
             >> unit.loadState
             >> unit.activeState
             >> unit.subState
             >> unit.following
             >> unit.unitPath
             >> unit.jobId
             >> unit.jobType
             >> unit.jobPath;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdUnitFileInfo &file)
{
    argument.beginStructure();
    argument << file.unitFilePath << file.state;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdUnitFileInfo &file)
{
    argument.beginStructure();
    argument >> file.unitFilePath >> file.state;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const SystemdExecStartEntry &entry)
{
    argument.beginStructure();
    argument << entry.path
             << entry.argv
             << entry.ignoreErrors
             << entry.startTimestamp
             << entry.startTimestampMonotonic
             << entry.exitTimestamp
             << entry.exitTimestampMonotonic
             << entry.pid
             << entry.exitCode
             << entry.exitStatus;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SystemdExecStartEntry &entry)
{
    argument.beginStructure();
    argument >> entry.path
             >> entry.argv
             >> entry.ignoreErrors
             >> entry.startTimestamp
             >> entry.startTimestampMonotonic
             >> entry.exitTimestamp
             >> entry.exitTimestampMonotonic
             >> entry.pid
             >> entry.exitCode
             >> entry.exitStatus;
    argument.endStructure();
    return argument;
}

SystemdUserManager::SystemdUserManager(QObject *parent)
    : QObject(parent)
    , m_model(new ServiceModel(this))
    , m_refreshCoalesceTimer(new QTimer(this))
{
    registerDBusMetaTypes();

    m_refreshCoalesceTimer->setSingleShot(true);
    m_refreshCoalesceTimer->setTimerType(Qt::CoarseTimer);
    m_refreshCoalesceTimer->setInterval(200);
    connect(m_refreshCoalesceTimer, &QTimer::timeout,
            this, &SystemdUserManager::refresh);

    subscribeToSystemd();
}

SystemdUserManager::~SystemdUserManager()
{
    const QList<QProcess *> childProcesses = findChildren<QProcess *>();
    for (QProcess *proc : childProcesses) {
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(200);
        }
    }
}

void SystemdUserManager::registerDBusMetaTypes()
{
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;
    qDBusRegisterMetaType<SystemdUnitInfo>();
    qDBusRegisterMetaType<QList<SystemdUnitInfo>>();
    qDBusRegisterMetaType<SystemdUnitFileInfo>();
    qDBusRegisterMetaType<QList<SystemdUnitFileInfo>>();
    qDBusRegisterMetaType<SystemdExecStartEntry>();
    qDBusRegisterMetaType<QList<SystemdExecStartEntry>>();
}

void SystemdUserManager::subscribeToSystemd()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("UnitNew"),
                this,
                SLOT(onUnitNew(QString,QDBusObjectPath)));
    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("UnitRemoved"),
                this,
                SLOT(onUnitRemoved(QString,QDBusObjectPath)));
    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("JobRemoved"),
                this,
                SLOT(onJobRemoved(uint,QDBusObjectPath,QString,QString)));
    bus.connect(kSystemdService,
                kSystemdManagerPath,
                kSystemdManagerInterface,
                QStringLiteral("UnitFilesChanged"),
                this,
                SLOT(onUnitFilesChanged()));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("Subscribe"));
    QDBusPendingCall call = bus.asyncCall(msg);
    auto *watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            watcher, &QObject::deleteLater);
}

ServiceModel *SystemdUserManager::serviceModel() const
{
    return m_model;
}

bool SystemdUserManager::busy() const
{
    return m_busy;
}

QString SystemdUserManager::lastError() const
{
    return m_lastError;
}

QString SystemdUserManager::statusMessage() const
{
    return m_statusMessage;
}

bool SystemdUserManager::appActive() const
{
    return m_appActive;
}

void SystemdUserManager::setAppActive(bool active)
{
    if (m_appActive == active) {
        return;
    }
    m_appActive = active;
    emit appActiveChanged();

    if (!m_appActive) {
        if (m_refreshCoalesceTimer->isActive()) {
            m_refreshCoalesceTimer->stop();
            m_pendingRefresh = true;
        }
        return;
    }

    if (m_pendingRefresh) {
        m_pendingRefresh = false;
        refresh();
    }
}

bool SystemdUserManager::pendingRefresh() const
{
    return m_pendingRefresh;
}

bool SystemdUserManager::metadataDirty() const
{
    return m_metadataDirty;
}

void SystemdUserManager::setBusy(bool busy)
{
    if (m_busy == busy) {
        return;
    }
    m_busy = busy;
    emit busyChanged();
}

void SystemdUserManager::setLastError(const QString &error)
{
    if (m_lastError == error) {
        return;
    }
    m_lastError = error;
    emit lastErrorChanged();
}

void SystemdUserManager::setStatusMessage(const QString &message)
{
    if (m_statusMessage == message) {
        return;
    }
    m_statusMessage = message;
    emit statusMessageChanged();
}

void SystemdUserManager::scheduleRefresh()
{
    if (!m_appActive) {
        m_pendingRefresh = true;
        return;
    }
    m_refreshCoalesceTimer->start();
}

void SystemdUserManager::onUnitNew(const QString &unitName, const QDBusObjectPath &)
{
    if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        return;
    }
    scheduleRefresh();
}

void SystemdUserManager::onUnitRemoved(const QString &unitName, const QDBusObjectPath &)
{
    if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        return;
    }
    scheduleRefresh();
}

void SystemdUserManager::onJobRemoved(uint,
                                      const QDBusObjectPath &jobPath,
                                      const QString &unitName,
                                      const QString &result)
{
    const QString path = jobPath.path();
    bool wasPending = false;
    if (!path.isEmpty() && m_pendingJobs.contains(path)) {
        const PendingJob job = m_pendingJobs.take(path);
        wasPending = true;
        completeServiceAction(job.unitName,
                              job.action,
                              result == QLatin1String("done"),
                              result);
    } else if (!path.isEmpty()) {
        if (m_recentCompletedJobs.size() >= 32) {
            m_recentCompletedJobs.clear();
        }
        m_recentCompletedJobs.insert(path, result);
    }

    if (!wasPending && unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        scheduleRefresh();
    }
}

void SystemdUserManager::onUnitFilesChanged()
{
    m_metadataDirty = true;
    scheduleRefresh();
}

QString SystemdUserManager::formatDisplayName(const QString &unitName)
{
    QString name = unitName.trimmed();
    if (name.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        name.chop(8);
    }
    const QLatin1String toyPrefix("harbour-sailtoys-");
    if (name.startsWith(toyPrefix, Qt::CaseInsensitive) && name.size() > toyPrefix.size()) {
        name = name.mid(toyPrefix.size());
    }
    return name;
}

QVector<ServiceUnit> SystemdUserManager::parseListUnitsOutput(const QString &output)
{
    QVector<ServiceUnit> units;
    const QStringList lines = output.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    const QRegularExpression wsRe(QStringLiteral("\\s+"));

    for (const QString &rawLine : lines) {
        QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        // Strip leading bullet symbol if present (unicode bullet or ASCII '*')
        if (line.startsWith(QChar(0x25CF)) || line.startsWith(QLatin1Char('*'))) {
            line = line.mid(1).trimmed();
        }

        const QStringList tokens = line.split(wsRe, QString::SkipEmptyParts);
        if (tokens.size() < 4) {
            continue;
        }

        const QString unitName = tokens.at(0);
        if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }

        ServiceUnit u;
        u.unitName = unitName;
        u.displayName = formatDisplayName(unitName);
        u.loadState = tokens.at(1);
        u.activeState = tokens.at(2);
        u.subState = tokens.at(3);
        if (tokens.size() > 4) {
            u.description = QStringList(tokens.mid(4)).join(QLatin1Char(' '));
        }
        units.append(u);
    }
    return units;
}

QMap<QString, QString> SystemdUserManager::parseListUnitFilesOutput(const QString &output)
{
    QMap<QString, QString> unitFiles;
    const QStringList lines = output.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    const QRegularExpression wsRe(QStringLiteral("\\s+"));

    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        const QStringList tokens = line.split(wsRe, QString::SkipEmptyParts);
        if (tokens.size() < 2) {
            continue;
        }
        const QString unitName = tokens.at(0);
        if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }
        // Ignore template unit files ending in @.service
        if (unitName.endsWith(QLatin1String("@.service"), Qt::CaseInsensitive)) {
            continue;
        }
        unitFiles.insert(unitName, tokens.at(1));
    }
    return unitFiles;
}

QVector<ServiceUnit> SystemdUserManager::unitsFromDBus(const QList<SystemdUnitInfo> &dbusUnits)
{
    QVector<ServiceUnit> units;
    units.reserve(dbusUnits.size());

    for (const SystemdUnitInfo &info : dbusUnits) {
        if (!info.id.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }
        ServiceUnit u;
        u.unitName = info.id;
        u.displayName = formatDisplayName(info.id);
        u.description = info.description;
        u.loadState = info.loadState;
        u.activeState = info.activeState;
        u.subState = info.subState;
        units.append(u);
    }
    return units;
}

QMap<QString, QString> SystemdUserManager::unitFilesFromDBus(
    const QList<SystemdUnitFileInfo> &dbusFiles,
    QMap<QString, QString> *fragmentPathsOut)
{
    QMap<QString, QString> unitFiles;
    for (const SystemdUnitFileInfo &info : dbusFiles) {
        const QString unitName = QFileInfo(info.unitFilePath).fileName();
        if (!unitName.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
            continue;
        }
        if (unitName.endsWith(QLatin1String("@.service"), Qt::CaseInsensitive)) {
            continue;
        }
        if (!unitFiles.contains(unitName)) {
            unitFiles.insert(unitName, info.state);
            if (fragmentPathsOut) {
                fragmentPathsOut->insert(unitName, info.unitFilePath);
            }
        }
    }
    return unitFiles;
}

QVector<ServiceUnit> SystemdUserManager::mergeUnits(const QVector<ServiceUnit> &loadedUnits,
                                                    const QMap<QString, QString> &unitFiles)
{
    QVector<ServiceUnit> merged;
    merged.reserve(loadedUnits.size() + unitFiles.size());

    QMap<QString, int> indexByName;
    for (const ServiceUnit &unit : loadedUnits) {
        ServiceUnit copy = unit;
        if (copy.displayName.isEmpty()) {
            copy.displayName = formatDisplayName(copy.unitName);
        }
        if (unitFiles.contains(copy.unitName)) {
            copy.unitFileState = unitFiles.value(copy.unitName);
        }
        indexByName.insert(copy.unitName, merged.size());
        merged.append(copy);
    }

    for (auto it = unitFiles.constBegin(); it != unitFiles.constEnd(); ++it) {
        if (indexByName.contains(it.key())) {
            continue;
        }
        ServiceUnit u;
        u.unitName = it.key();
        u.displayName = formatDisplayName(u.unitName);
        u.loadState = QStringLiteral("loaded");
        u.activeState = QStringLiteral("inactive");
        u.subState = QStringLiteral("dead");
        u.unitFileState = it.value();
        merged.append(u);
    }

    return merged;
}

QVariantMap SystemdUserManager::parseShowOutput(const QString &output)
{
    QMap<QString, QString> rawProps;
    const QStringList lines = output.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        const int eqIdx = rawLine.indexOf(QLatin1Char('='));
        if (eqIdx <= 0) {
            continue;
        }
        const QString key = rawLine.left(eqIdx).trimmed();
        const QString val = rawLine.mid(eqIdx + 1).trimmed();
        rawProps.insert(key, val);
    }

    const QString unitFileState = rawProps.value(QStringLiteral("UnitFileState"));
    const QString mainPidStr = rawProps.value(QStringLiteral("MainPID"));
    bool pidOk = false;
    const int mainPid = mainPidStr.toInt(&pidOk);

    QVariantMap result;
    result.insert(QStringLiteral("id"), rawProps.value(QStringLiteral("Id")));
    result.insert(QStringLiteral("description"), rawProps.value(QStringLiteral("Description")));
    result.insert(QStringLiteral("loadState"), rawProps.value(QStringLiteral("LoadState")));
    result.insert(QStringLiteral("activeState"), rawProps.value(QStringLiteral("ActiveState")));
    result.insert(QStringLiteral("subState"), rawProps.value(QStringLiteral("SubState")));
    result.insert(QStringLiteral("unitFileState"), unitFileState);
    result.insert(QStringLiteral("fragmentPath"), rawProps.value(QStringLiteral("FragmentPath")));
    result.insert(QStringLiteral("execStart"),
                  formatExecStartValue(rawProps.value(QStringLiteral("ExecStart"))));
    result.insert(QStringLiteral("mainPid"), pidOk ? mainPid : 0);
    result.insert(QStringLiteral("activeSince"),
                  rawProps.value(QStringLiteral("ActiveEnterTimestamp")));
    result.insert(QStringLiteral("canToggleEnable"),
                  unitFileState == QLatin1String("enabled")
                      || unitFileState == QLatin1String("disabled"));
    return result;
}

QString SystemdUserManager::parseExecStartVariant(const QVariant &value)
{
    if (!value.isValid()) {
        return QString();
    }
    if (value.type() == QVariant::String) {
        return formatExecStartValue(value.toString());
    }
    if (value.canConvert<QList<SystemdExecStartEntry>>()) {
        const QList<SystemdExecStartEntry> entries = value.value<QList<SystemdExecStartEntry>>();
        for (const SystemdExecStartEntry &entry : entries) {
            if (!entry.argv.isEmpty()) {
                return entry.argv.join(QLatin1Char(' '));
            }
            if (!entry.path.isEmpty()) {
                return entry.path;
            }
        }
    }
    if (value.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = value.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::ArrayType) {
            QList<SystemdExecStartEntry> entries;
            arg.beginArray();
            while (!arg.atEnd()) {
                SystemdExecStartEntry entry;
                arg >> entry;
                entries.append(entry);
            }
            arg.endArray();

            for (const SystemdExecStartEntry &entry : entries) {
                if (!entry.argv.isEmpty()) {
                    return entry.argv.join(QLatin1Char(' '));
                }
                if (!entry.path.isEmpty()) {
                    return entry.path;
                }
            }
        }
    }
    return QString();
}

QVariantMap SystemdUserManager::buildUnitDetailsMap(const QVariantMap &unitProps,
                                                    const QVariantMap &serviceProps)
{
    const QString unitFileState = unitProps.value(QStringLiteral("UnitFileState")).toString();
    const uint mainPid = serviceProps.value(QStringLiteral("MainPID")).toUInt();

    QVariantMap result;
    result.insert(QStringLiteral("id"), unitProps.value(QStringLiteral("Id")).toString());
    result.insert(QStringLiteral("description"),
                  unitProps.value(QStringLiteral("Description")).toString());
    result.insert(QStringLiteral("loadState"),
                  unitProps.value(QStringLiteral("LoadState")).toString());
    result.insert(QStringLiteral("activeState"),
                  unitProps.value(QStringLiteral("ActiveState")).toString());
    result.insert(QStringLiteral("subState"),
                  unitProps.value(QStringLiteral("SubState")).toString());
    result.insert(QStringLiteral("unitFileState"), unitFileState);
    result.insert(QStringLiteral("fragmentPath"),
                  unitProps.value(QStringLiteral("FragmentPath")).toString());
    result.insert(QStringLiteral("execStart"),
                  parseExecStartVariant(serviceProps.value(QStringLiteral("ExecStart"))));
    result.insert(QStringLiteral("mainPid"), static_cast<int>(mainPid));
    result.insert(QStringLiteral("activeSince"),
                  formatTimestampVariant(unitProps.value(QStringLiteral("ActiveEnterTimestamp"))));
    result.insert(QStringLiteral("canToggleEnable"),
                  unitFileState == QLatin1String("enabled")
                      || unitFileState == QLatin1String("disabled"));
    return result;
}

QStringList SystemdUserManager::iconCandidatesForUnit(const QString &unitName)
{
    QString base = unitName.trimmed();
    if (base.endsWith(QLatin1String(".service"), Qt::CaseInsensitive)) {
        base.chop(8);
    }
    if (base.isEmpty()) {
        return QStringList();
    }

    QStringList candidates;
    auto addCandidate = [&candidates](const QString &cand) {
        if (!cand.isEmpty() && !candidates.contains(cand)) {
            candidates.append(cand);
        }
    };

    addCandidate(base);
    if (base.endsWith(QLatin1String("-daemon"), Qt::CaseInsensitive)) {
        addCandidate(base.left(base.size() - 7));
    }

    const QLatin1String toyPrefix("harbour-sailtoys-");
    if (base.startsWith(toyPrefix, Qt::CaseInsensitive)) {
        const QString stripped = base.mid(toyPrefix.size());
        addCandidate(stripped);
        if (stripped.endsWith(QLatin1String("-daemon"), Qt::CaseInsensitive)) {
            const QString core = stripped.left(stripped.size() - 7);
            addCandidate(core);
            addCandidate(QStringLiteral("harbour-") + core);
        } else {
            addCandidate(QStringLiteral("harbour-") + stripped);
        }
    } else if (!base.startsWith(QLatin1String("harbour-"), Qt::CaseInsensitive)) {
        addCandidate(QStringLiteral("harbour-") + base);
        if (base.endsWith(QLatin1String("-daemon"), Qt::CaseInsensitive)) {
            addCandidate(QStringLiteral("harbour-") + base.left(base.size() - 7));
        }
    }

    return candidates;
}

bool SystemdUserManager::isToyUnit(const QString &unitName,
                                   const QString &unitFileContent,
                                   const QStringList &installedIcons)
{
    const QString trimmedName = unitName.trimmed();
    if (trimmedName.startsWith(QLatin1String("harbour-sailtoys-"), Qt::CaseInsensitive)) {
        return true;
    }
    if (trimmedName.contains(QLatin1String("snapshare"), Qt::CaseInsensitive)) {
        return true;
    }
    if (unitFileContent.contains(QLatin1String("X-SailToys"), Qt::CaseInsensitive)) {
        return true;
    }

    if (!installedIcons.isEmpty()) {
        QStringList iconBases;
        iconBases.reserve(installedIcons.size());
        for (const QString &entry : installedIcons) {
            iconBases.append(normalizedIconBase(entry));
        }
        const QStringList candidates = iconCandidatesForUnit(trimmedName);
        for (const QString &cand : candidates) {
            if (cand == QLatin1String("harbour-sailtoys")) {
                continue;
            }
            if (iconBases.contains(cand, Qt::CaseInsensitive)) {
                return true;
            }
        }
    }

    return false;
}

QString SystemdUserManager::resolveUnitIcon(const QString &unitName,
                                            bool isToy,
                                            const QStringList &installedIcons,
                                            const QString &iconDir)
{
    if (!installedIcons.isEmpty()) {
        QMap<QString, QString> byLowerBase;
        for (const QString &entry : installedIcons) {
            const QString fileName = QFileInfo(entry).fileName();
            const QString base = normalizedIconBase(fileName);
            if (!base.isEmpty()) {
                byLowerBase.insert(base.toLower(), fileName);
            }
        }

        const QStringList candidates = iconCandidatesForUnit(unitName);
        for (const QString &cand : candidates) {
            const QString key = cand.toLower();
            if (byLowerBase.contains(key)) {
                QString fileName = byLowerBase.value(key);
                if (!fileName.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) {
                    fileName += QLatin1String(".png");
                }
                const QString fullPath = QDir(iconDir).filePath(fileName);
                return QUrl::fromLocalFile(fullPath).toString();
            }
        }
    }

    return isToy
        ? QStringLiteral("image://theme/icon-m-developer-mode")
        : QStringLiteral("image://theme/icon-m-service-devices");
}

QStringList SystemdUserManager::defaultDesktopDirs()
{
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QStringList dirs;
    if (!dataHome.isEmpty()) {
        dirs << QDir(dataHome).filePath(QStringLiteral("applications"));
    }
    dirs << QStringLiteral("/usr/share/applications")
         << QStringLiteral("/usr/local/share/applications");
    return dirs;
}

QVariantMap SystemdUserManager::parseDesktopEntry(const QString &content)
{
    QVariantMap out;
    out.insert(QStringLiteral("valid"), false);
    if (content.trimmed().isEmpty()) {
        return out;
    }

    bool inDesktopEntry = false;
    QString typeVal;
    QString nameVal;
    QString execVal;
    QString appTypeVal;
    bool noDisplay = false;
    bool hidden = false;

    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            inDesktopEntry = (line == QLatin1String("[Desktop Entry]"));
            continue;
        }
        if (!inDesktopEntry) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) {
            continue;
        }
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Type")) {
            typeVal = val;
        } else if (key == QLatin1String("Name") && nameVal.isEmpty()) {
            nameVal = val;
        } else if (key == QLatin1String("Exec")) {
            execVal = val;
        } else if (key == QLatin1String("X-Nemo-Application-Type")) {
            appTypeVal = val;
        } else if (key == QLatin1String("NoDisplay")) {
            noDisplay = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        } else if (key == QLatin1String("Hidden")) {
            hidden = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        }
    }

    if (!typeVal.isEmpty() && typeVal != QLatin1String("Application")) {
        return out;
    }
    if (noDisplay || hidden || execVal.isEmpty()) {
        return out;
    }

    // Tokenize Exec honoring quotes and strip freedesktop field codes (%u, %f, etc.).
    QStringList tokens;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool escape = false;
    for (int i = 0; i < execVal.size(); ++i) {
        const QChar ch = execVal.at(i);
        if (escape) {
            current.append(ch);
            escape = false;
            continue;
        }
        if (ch == QLatin1Char('\\') && !inSingle) {
            escape = true;
            continue;
        }
        if (ch == QLatin1Char('\'') && !inDouble) {
            inSingle = !inSingle;
            continue;
        }
        if (ch == QLatin1Char('"') && !inSingle) {
            inDouble = !inDouble;
            continue;
        }
        if (ch.isSpace() && !inSingle && !inDouble) {
            if (!current.isEmpty()) {
                tokens.append(current);
                current.clear();
            }
            continue;
        }
        current.append(ch);
    }
    if (!current.isEmpty()) {
        tokens.append(current);
    }

    QStringList filtered;
    for (const QString &tok : tokens) {
        if (tok.startsWith(QLatin1Char('%')) && tok.size() == 2) {
            continue;
        }
        filtered.append(tok);
    }
    if (filtered.isEmpty()) {
        return out;
    }

    out.insert(QStringLiteral("valid"), true);
    out.insert(QStringLiteral("program"), filtered.takeFirst());
    out.insert(QStringLiteral("arguments"), filtered);
    out.insert(QStringLiteral("appType"), appTypeVal);
    out.insert(QStringLiteral("name"), nameVal);
    return out;
}

QString SystemdUserManager::resolveDesktopFile(const QString &unitName,
                                                 const QString &unitFileContent,
                                                 const QStringList &desktopDirs)
{
    auto tryDesktopPath = [](const QString &candidatePath) -> QString {
        if (candidatePath.isEmpty() || !QFileInfo::exists(candidatePath)) {
            return QString();
        }
        const QString base = QFileInfo(candidatePath).fileName();
        if (base == QLatin1String("harbour-sailtoys.desktop")) {
            return QString();
        }
        const QVariantMap parsed = parseDesktopEntry(readUnitFileText(candidatePath));
        if (parsed.value(QStringLiteral("valid")).toBool()) {
            return QFileInfo(candidatePath).absoluteFilePath();
        }
        return QString();
    };

    if (!unitFileContent.isEmpty()) {
        const QStringList lines = unitFileContent.split(QLatin1Char('\n'), QString::SkipEmptyParts);
        for (const QString &rawLine : lines) {
            const QString line = rawLine.trimmed();
            if (line.startsWith(QLatin1String("X-SailToys-Desktop="))) {
                QString target = line.mid(19).trimmed();
                if (!target.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
                    target += QLatin1String(".desktop");
                }
                if (QFileInfo(target).isAbsolute()) {
                    const QString resolved = tryDesktopPath(target);
                    if (!resolved.isEmpty()) {
                        return resolved;
                    }
                } else {
                    for (const QString &dir : desktopDirs) {
                        const QString resolved = tryDesktopPath(QDir(dir).filePath(target));
                        if (!resolved.isEmpty()) {
                            return resolved;
                        }
                    }
                }
            }
        }
    }

    const QStringList candidates = iconCandidatesForUnit(unitName);
    for (const QString &cand : candidates) {
        if (cand == QLatin1String("harbour-sailtoys")) {
            continue;
        }
        const QString fileName = cand + QLatin1String(".desktop");
        for (const QString &dir : desktopDirs) {
            const QString resolved = tryDesktopPath(QDir(dir).filePath(fileName));
            if (!resolved.isEmpty()) {
                return resolved;
            }
        }
    }

    return QString();
}

QString SystemdUserManager::cleanJournalOutput(const QString &rawOutput)
{
    const QStringList lines = rawOutput.split(QLatin1Char('\n'));
    QStringList kept;
    kept.reserve(lines.size());

    for (const QString &rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        if (trimmed.startsWith(QLatin1String("-- Logs begin at "))
            || trimmed.startsWith(QLatin1String("-- Journal begins at "))
            || trimmed == QLatin1String("-- No entries --")
            || trimmed.startsWith(QLatin1String("No journal files were found"))) {
            continue;
        }
        kept.append(rawLine);
    }

    if (kept.isEmpty()) {
        return QStringLiteral("No journal logs found for this unit.");
    }
    return kept.join(QLatin1Char('\n'));
}

QStringList SystemdUserManager::scanInstalledAppIcons(const QString &iconDir)
{
    QDir dir(iconDir);
    if (!dir.exists()) {
        return QStringList();
    }
    return dir.entryList(QStringList() << QStringLiteral("*.png"), QDir::Files | QDir::Readable);
}

QString SystemdUserManager::findUnitFilePath(const QString &unitName)
{
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QStringList searchDirs = {
        configHome + QStringLiteral("/systemd/user"),
        QStringLiteral("/etc/systemd/user"),
        QStringLiteral("/usr/local/lib/systemd/user"),
        QStringLiteral("/usr/lib/systemd/user"),
        QStringLiteral("/lib/systemd/user")
    };

    for (const QString &dir : searchDirs) {
        const QString candidate = QDir(dir).filePath(unitName);
        if (QFileInfo::exists(candidate)) {
            return candidate;
        }
    }
    return QString();
}

QString SystemdUserManager::readUnitFileText(const QString &path)
{
    if (path.isEmpty()) {
        return QString();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromUtf8(file.read(65536));
}

QString SystemdUserManager::extractDescriptionFromUnitFile(const QString &content)
{
    const QStringList lines = content.split(QLatin1Char('\n'), QString::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("Description="))) {
            return trimmed.mid(12).trimmed();
        }
    }
    return QString();
}

void SystemdUserManager::refresh()
{
    m_pendingRefresh = false;
    if (m_refreshCoalesceTimer->isActive()) {
        m_refreshCoalesceTimer->stop();
    }

    if (m_refreshInProgress) {
        m_refreshQueued = true;
        return;
    }

    m_refreshInProgress = true;
    m_refreshQueued = false;
    m_refreshPendingCalls = 2;
    m_refreshUnitsOk = false;
    m_refreshFilesOk = false;
    m_refreshError.clear();
    m_pendingUnits.clear();
    m_pendingUnitFiles.clear();
    m_pendingFragmentPaths.clear();

    setBusy(true);
    setLastError(QString());

    QDBusConnection bus = QDBusConnection::sessionBus();

    QDBusMessage listUnitsMsg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("ListUnits"));
    auto *unitsWatcher = new QDBusPendingCallWatcher(bus.asyncCall(listUnitsMsg), this);
    connect(unitsWatcher, &QDBusPendingCallWatcher::finished,
            this, [this, unitsWatcher]() {
        const QDBusPendingReply<QList<SystemdUnitInfo>> reply = *unitsWatcher;
        unitsWatcher->deleteLater();

        if (reply.isError()) {
            m_refreshError = reply.error().message();
        } else {
            m_refreshUnitsOk = true;
            m_pendingUnits = unitsFromDBus(reply.value());
        }

        if (--m_refreshPendingCalls == 0) {
            finishRefresh();
        }
    });

    QDBusMessage listFilesMsg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("ListUnitFiles"));
    auto *filesWatcher = new QDBusPendingCallWatcher(bus.asyncCall(listFilesMsg), this);
    connect(filesWatcher, &QDBusPendingCallWatcher::finished,
            this, [this, filesWatcher]() {
        const QDBusPendingReply<QList<SystemdUnitFileInfo>> reply = *filesWatcher;
        filesWatcher->deleteLater();

        if (reply.isError()) {
            if (m_refreshError.isEmpty()) {
                m_refreshError = reply.error().message();
            }
        } else {
            m_refreshFilesOk = true;
            m_pendingUnitFiles = unitFilesFromDBus(reply.value(), &m_pendingFragmentPaths);
        }

        if (--m_refreshPendingCalls == 0) {
            finishRefresh();
        }
    });
}

void SystemdUserManager::finishRefresh()
{
    m_refreshInProgress = false;

    if (!m_refreshUnitsOk && !m_refreshFilesOk) {
        setLastError(m_refreshError.isEmpty()
                         ? QStringLiteral("Failed to query systemd --user")
                         : m_refreshError);
    }

    QVector<ServiceUnit> merged = mergeUnits(m_pendingUnits, m_pendingUnitFiles);

    if (m_metadataDirty || !m_iconsScanned) {
        m_cachedInstalledIcons = scanInstalledAppIcons(kIconDir);
        m_iconsScanned = true;
        m_metaCache.clear();
        m_metadataDirty = false;
    }

    for (ServiceUnit &unit : merged) {
        const auto cachedIt = m_metaCache.constFind(unit.unitName);
        if (cachedIt != m_metaCache.constEnd()) {
            unit.fragmentPath = cachedIt->fragmentPath;
            unit.isToy = cachedIt->isToy;
            unit.iconSource = cachedIt->iconSource;
            unit.desktopFile = cachedIt->desktopFile;
            if (unit.description.isEmpty()) {
                unit.description = cachedIt->description;
            }
            continue;
        }

        QString path = m_pendingFragmentPaths.value(unit.unitName);
        if (path.isEmpty()) {
            path = findUnitFilePath(unit.unitName);
        }
        unit.fragmentPath = path;
        const QString content = readUnitFileText(path);
        if (unit.description.isEmpty() && !content.isEmpty()) {
            unit.description = extractDescriptionFromUnitFile(content);
        }
        unit.desktopFile = resolveDesktopFile(unit.unitName, content);
        unit.isToy = isToyUnit(unit.unitName, content, m_cachedInstalledIcons) || !unit.desktopFile.isEmpty();
        unit.iconSource = resolveUnitIcon(unit.unitName, unit.isToy, m_cachedInstalledIcons, kIconDir);

        UnitMetaCache entry;
        entry.fragmentPath = unit.fragmentPath;
        entry.isToy = unit.isToy;
        entry.iconSource = unit.iconSource;
        entry.desktopFile = unit.desktopFile;
        entry.description = unit.description;
        m_metaCache.insert(unit.unitName, entry);
    }

    m_model->setAllServices(merged);
    setStatusMessage(QStringLiteral("%1 toys / %2 services")
                         .arg(m_model->toyCount())
                         .arg(m_model->totalCount()));
    setBusy(false);
    emit refreshCompleted();

    if (m_refreshQueued) {
        m_refreshQueued = false;
        refresh();
    }
}

void SystemdUserManager::completeServiceAction(const QString &unitName,
                                               const QString &action,
                                               bool success,
                                               const QString &detail)
{
    QString msg;
    if (success) {
        msg = QStringLiteral("%1: %2 succeeded").arg(unitName, action);
    } else if (!detail.isEmpty()) {
        msg = QStringLiteral("%1: %2 failed (%3)").arg(unitName, action, detail);
    } else {
        msg = QStringLiteral("%1: %2 failed").arg(unitName, action);
    }

    if (!success) {
        setLastError(msg);
    }
    setStatusMessage(msg);
    setBusy(false);

    refresh();
    emit serviceActionCompleted(unitName, action, success, msg);
}

void SystemdUserManager::runUnitControlAction(const QString &unitName,
                                              const QString &action,
                                              const QString &dbusMethod)
{
    if (unitName.trimmed().isEmpty()) {
        return;
    }

    setBusy(true);
    setLastError(QString());

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        dbusMethod);
    msg << unitName << QStringLiteral("replace");

    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this, watcher, unitName, action]() {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();

        if (reply.isError()) {
            const QString errMsg = reply.error().message().trimmed().isEmpty()
                ? QStringLiteral("%1: %2 failed").arg(unitName, action)
                : reply.error().message().trimmed();
            setLastError(errMsg);
            setStatusMessage(errMsg);
            setBusy(false);
            refresh();
            emit serviceActionCompleted(unitName, action, false, errMsg);
            return;
        }

        const QString jobPath = reply.value().path();
        if (jobPath.isEmpty() || jobPath == QLatin1String("/")) {
            completeServiceAction(unitName, action, true);
            return;
        }

        if (m_recentCompletedJobs.contains(jobPath)) {
            const QString result = m_recentCompletedJobs.take(jobPath);
            completeServiceAction(unitName,
                                  action,
                                  result == QLatin1String("done"),
                                  result);
            return;
        }

        m_pendingJobs.insert(jobPath, PendingJob{unitName, action});

        // Safety fallback in case JobRemoved is missed (e.g. if Subscribe failed).
        QTimer::singleShot(8000, this, [this, jobPath]() {
            if (!m_pendingJobs.contains(jobPath)) {
                return;
            }
            const PendingJob job = m_pendingJobs.take(jobPath);
            completeServiceAction(job.unitName, job.action, true);
        });
    });
}

void SystemdUserManager::startService(const QString &unitName)
{
    runUnitControlAction(unitName, QStringLiteral("start"), QStringLiteral("StartUnit"));
}

void SystemdUserManager::stopService(const QString &unitName)
{
    runUnitControlAction(unitName, QStringLiteral("stop"), QStringLiteral("StopUnit"));
}

void SystemdUserManager::restartService(const QString &unitName)
{
    runUnitControlAction(unitName, QStringLiteral("restart"), QStringLiteral("RestartUnit"));
}

void SystemdUserManager::setServiceEnabled(const QString &unitName, bool enabled)
{
    if (unitName.trimmed().isEmpty()) {
        return;
    }

    const QString action = enabled ? QStringLiteral("enable") : QStringLiteral("disable");
    setBusy(true);
    setLastError(QString());

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        enabled ? QStringLiteral("EnableUnitFiles") : QStringLiteral("DisableUnitFiles"));
    if (enabled) {
        msg << QStringList{unitName} << false << true;
    } else {
        msg << QStringList{unitName} << false;
    }

    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this, watcher, unitName, action]() {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();

        if (reply.type() == QDBusMessage::ErrorMessage) {
            const QString errMsg = reply.errorMessage().trimmed().isEmpty()
                ? QStringLiteral("%1: %2 failed").arg(unitName, action)
                : reply.errorMessage().trimmed();
            setLastError(errMsg);
            setStatusMessage(errMsg);
            setBusy(false);
            refresh();
            emit serviceActionCompleted(unitName, action, false, errMsg);
            return;
        }

        // Reload systemd unit state so UnitFileState reflects enable/disable changes.
        QDBusMessage reloadMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            kSystemdManagerPath,
            kSystemdManagerInterface,
            QStringLiteral("Reload"));
        auto *reloadWatcher = new QDBusPendingCallWatcher(
            QDBusConnection::sessionBus().asyncCall(reloadMsg), this);
        connect(reloadWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, reloadWatcher, unitName, action]() {
            const QDBusMessage reloadReply = reloadWatcher->reply();
            reloadWatcher->deleteLater();

            const bool ok = (reloadReply.type() != QDBusMessage::ErrorMessage);
            m_metadataDirty = true;
            if (!ok) {
                const QString errMsg = reloadReply.errorMessage().trimmed().isEmpty()
                    ? QStringLiteral("%1: %2 failed").arg(unitName, action)
                    : reloadReply.errorMessage().trimmed();
                setLastError(errMsg);
                setStatusMessage(errMsg);
                setBusy(false);
                refresh();
                emit serviceActionCompleted(unitName, action, false, errMsg);
                return;
            }

            completeServiceAction(unitName, action, true);
        });
    });
}

void SystemdUserManager::getUnitDetails(const QString &unitName)
{
    if (unitName.trimmed().isEmpty()) {
        emit unitDetailsLoaded(unitName, QVariantMap());
        return;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusMessage loadMsg = QDBusMessage::createMethodCall(
        kSystemdService,
        kSystemdManagerPath,
        kSystemdManagerInterface,
        QStringLiteral("LoadUnit"));
    loadMsg << unitName;

    auto *loadWatcher = new QDBusPendingCallWatcher(bus.asyncCall(loadMsg), this);
    connect(loadWatcher, &QDBusPendingCallWatcher::finished,
            this, [this, loadWatcher, unitName]() {
        const QDBusPendingReply<QDBusObjectPath> reply = *loadWatcher;
        loadWatcher->deleteLater();

        if (reply.isError()) {
            setLastError(reply.error().message().trimmed());
            emit unitDetailsLoaded(unitName, QVariantMap());
            return;
        }

        const QString unitPath = reply.value().path();
        if (unitPath.isEmpty()) {
            emit unitDetailsLoaded(unitName, QVariantMap());
            return;
        }

        struct UnitDetailsRequest {
            QString unitName;
            QVariantMap unitProps;
            QVariantMap serviceProps;
            int remaining = 2;
            bool hadError = false;
            QString errorMessage;
        };

        auto req = std::make_shared<UnitDetailsRequest>();
        req->unitName = unitName;

        QDBusConnection sessionBus = QDBusConnection::sessionBus();

        QDBusMessage unitPropsMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            unitPath,
            kDBusPropertiesInterface,
            QStringLiteral("GetAll"));
        unitPropsMsg << QString(kSystemdUnitInterface);

        auto *unitPropsWatcher = new QDBusPendingCallWatcher(
            sessionBus.asyncCall(unitPropsMsg), this);
        connect(unitPropsWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, unitPropsWatcher, req]() {
            const QDBusPendingReply<QVariantMap> propsReply = *unitPropsWatcher;
            unitPropsWatcher->deleteLater();

            if (propsReply.isError()) {
                req->hadError = true;
                req->errorMessage = propsReply.error().message().trimmed();
            } else {
                req->unitProps = propsReply.value();
            }

            if (--req->remaining == 0) {
                if (req->unitProps.isEmpty() && req->hadError) {
                    setLastError(req->errorMessage);
                    emit unitDetailsLoaded(req->unitName, QVariantMap());
                } else {
                    QVariantMap details = buildUnitDetailsMap(req->unitProps, req->serviceProps);
                    QString desktopFile = m_metaCache.value(req->unitName).desktopFile;
                    if (desktopFile.isEmpty()) {
                        const QString frag = details.value(QStringLiteral("fragmentPath")).toString();
                        desktopFile = resolveDesktopFile(req->unitName, readUnitFileText(frag));
                    }
                    details.insert(QStringLiteral("desktopFile"), desktopFile);
                    details.insert(QStringLiteral("hasUi"), !desktopFile.isEmpty());
                    emit unitDetailsLoaded(req->unitName, details);
                }
            }
        });

        QDBusMessage servicePropsMsg = QDBusMessage::createMethodCall(
            kSystemdService,
            unitPath,
            kDBusPropertiesInterface,
            QStringLiteral("GetAll"));
        servicePropsMsg << QString(kSystemdServiceInterface);

        auto *servicePropsWatcher = new QDBusPendingCallWatcher(
            sessionBus.asyncCall(servicePropsMsg), this);
        connect(servicePropsWatcher, &QDBusPendingCallWatcher::finished,
                this, [this, servicePropsWatcher, req]() {
            const QDBusPendingReply<QVariantMap> propsReply = *servicePropsWatcher;
            servicePropsWatcher->deleteLater();

            if (propsReply.isError()) {
                req->hadError = true;
                if (req->errorMessage.isEmpty()) {
                    req->errorMessage = propsReply.error().message().trimmed();
                }
            } else {
                req->serviceProps = propsReply.value();
            }

            if (--req->remaining == 0) {
                if (req->unitProps.isEmpty() && req->hadError) {
                    setLastError(req->errorMessage);
                    emit unitDetailsLoaded(req->unitName, QVariantMap());
                } else {
                    QVariantMap details = buildUnitDetailsMap(req->unitProps, req->serviceProps);
                    QString desktopFile = m_metaCache.value(req->unitName).desktopFile;
                    if (desktopFile.isEmpty()) {
                        const QString frag = details.value(QStringLiteral("fragmentPath")).toString();
                        desktopFile = resolveDesktopFile(req->unitName, readUnitFileText(frag));
                    }
                    details.insert(QStringLiteral("desktopFile"), desktopFile);
                    details.insert(QStringLiteral("hasUi"), !desktopFile.isEmpty());
                    emit unitDetailsLoaded(req->unitName, details);
                }
            }
        });
    });
}

void SystemdUserManager::startFallbackJournalQuery(const QString &unitName, int maxLines)
{
    auto *fallback = new QProcess(this);
    auto completed = std::make_shared<bool>(false);

    connect(fallback,
            static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this,
            [this, fallback, completed, unitName](int, QProcess::ExitStatus) {
        if (*completed) {
            return;
        }
        *completed = true;
        const QString cleaned = cleanJournalOutput(
            QString::fromUtf8(fallback->readAllStandardOutput()));
        fallback->deleteLater();
        emit journalLogsLoaded(unitName, cleaned);
    });

    connect(fallback,
            static_cast<void (QProcess::*)(QProcess::ProcessError)>(&QProcess::error),
            this,
            [this, fallback, completed, unitName](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart || *completed) {
            return;
        }
        *completed = true;
        fallback->deleteLater();
        emit journalLogsLoaded(unitName, QStringLiteral("No journal logs found for this unit."));
    });

    fallback->start(QStringLiteral("journalctl"),
                    { QStringLiteral("--user"),
                      QStringLiteral("-u"),
                      unitName,
                      QStringLiteral("-n"),
                      QString::number(maxLines),
                      QStringLiteral("--no-pager") });
}

void SystemdUserManager::getJournalLogs(const QString &unitName, int maxLines)
{
    if (unitName.trimmed().isEmpty()) {
        emit journalLogsLoaded(unitName, QStringLiteral("No journal logs found for this unit."));
        return;
    }

    const int lines = qBound(1, maxLines, 500);
    const QString uidArg = QStringLiteral("_UID=%1").arg(static_cast<unsigned long>(::getuid()));
    const QString unitMatchArg = QStringLiteral("_SYSTEMD_USER_UNIT=%1").arg(unitName);

    // Sailfish OS uses SplitMode=none in /etc/systemd/journald.conf, so query
    // the unified journal by _UID and _SYSTEMD_USER_UNIT first asynchronously.
    auto *primary = new QProcess(this);
    auto completed = std::make_shared<bool>(false);

    connect(primary,
            static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this,
            [this, primary, completed, unitName, lines](int exitCode, QProcess::ExitStatus exitStatus) {
        if (*completed) {
            return;
        }
        *completed = true;
        const QString cleaned = cleanJournalOutput(
            QString::fromUtf8(primary->readAllStandardOutput()));
        primary->deleteLater();

        if (exitStatus == QProcess::NormalExit
            && exitCode == 0
            && cleaned != QLatin1String("No journal logs found for this unit.")) {
            emit journalLogsLoaded(unitName, cleaned);
            return;
        }

        startFallbackJournalQuery(unitName, lines);
    });

    connect(primary,
            static_cast<void (QProcess::*)(QProcess::ProcessError)>(&QProcess::error),
            this,
            [this, primary, completed, unitName, lines](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart || *completed) {
            return;
        }
        *completed = true;
        primary->deleteLater();
        startFallbackJournalQuery(unitName, lines);
    });

    primary->start(QStringLiteral("journalctl"),
                   { uidArg,
                     unitMatchArg,
                     QStringLiteral("-n"),
                     QString::number(lines),
                     QStringLiteral("--no-pager") });
}

void SystemdUserManager::openToyUi(const QString &unitName)
{
    QString desktopFile = m_metaCache.value(unitName).desktopFile;
    if (desktopFile.isEmpty()) {
        QString frag = m_metaCache.value(unitName).fragmentPath;
        if (frag.isEmpty()) {
            frag = findUnitFilePath(unitName);
        }
        desktopFile = resolveDesktopFile(unitName, readUnitFileText(frag));
    }

    if (desktopFile.isEmpty()) {
        const QString msg = QStringLiteral("No UI desktop entry found for %1").arg(unitName);
        setLastError(msg);
        setStatusMessage(msg);
        emit toyUiOpened(unitName, false, msg);
        return;
    }

    const QVariantMap parsed = parseDesktopEntry(readUnitFileText(desktopFile));
    if (!parsed.value(QStringLiteral("valid")).toBool()) {
        const QString msg = QStringLiteral("Invalid desktop entry: %1").arg(desktopFile);
        setLastError(msg);
        setStatusMessage(msg);
        emit toyUiOpened(unitName, false, msg);
        return;
    }

    // Hint Lipstick launcher to show the native launching animation cleanly.
    QDBusMessage launchHint = QDBusMessage::createMethodCall(
        QStringLiteral("org.nemomobile.lipstick"),
        QStringLiteral("/LauncherModel"),
        QStringLiteral("org.nemomobile.lipstick.LauncherModel"),
        QStringLiteral("notifyLaunching"));
    launchHint << desktopFile;
    QDBusConnection::sessionBus().asyncCall(launchHint);

    const QString program = parsed.value(QStringLiteral("program")).toString();
    const QStringList args = parsed.value(QStringLiteral("arguments")).toStringList();
    const QString appType = parsed.value(QStringLiteral("appType")).toString();

    bool launched = false;
    if (!appType.isEmpty() && QFileInfo::exists(QStringLiteral("/usr/bin/invoker"))) {
        QStringList invokerArgs;
        invokerArgs << QStringLiteral("--type=") + appType
                    << QStringLiteral("--single-instance")
                    << program;
        invokerArgs.append(args);
        launched = QProcess::startDetached(QStringLiteral("/usr/bin/invoker"), invokerArgs);
    } else if (QFileInfo::exists(QStringLiteral("/usr/bin/gio"))) {
        launched = QProcess::startDetached(QStringLiteral("/usr/bin/gio"),
                                           { QStringLiteral("launch"), desktopFile });
    }

    if (!launched) {
        launched = QProcess::startDetached(program, args);
    }

    if (launched) {
        const QString appLabel = parsed.value(QStringLiteral("name")).toString();
        const QString msg = QStringLiteral("Opened %1")
            .arg(appLabel.isEmpty() ? formatDisplayName(unitName) : appLabel);
        setLastError(QString());
        setStatusMessage(msg);
        emit toyUiOpened(unitName, true, msg);
    } else {
        const QString msg = QStringLiteral("Failed to launch %1").arg(desktopFile);
        setLastError(msg);
        setStatusMessage(msg);
        emit toyUiOpened(unitName, false, msg);
    }
}
