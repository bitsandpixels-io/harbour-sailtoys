#include "SystemdUserManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>

#include <unistd.h>

namespace {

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

} // namespace

SystemdUserManager::SystemdUserManager(QObject *parent)
    : QObject(parent)
    , m_model(new ServiceModel(this))
{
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

SystemdUserManager::CommandResult SystemdUserManager::runCommand(const QString &program,
                                                                 const QStringList &args,
                                                                 int timeoutMs) const
{
    CommandResult res;
    QProcess proc;
    proc.start(program, args);
    if (!proc.waitForStarted(3000)) {
        res.stdErr = QStringLiteral("Failed to start %1: %2").arg(program, proc.errorString());
        return res;
    }
    res.started = true;
    if (!proc.waitForFinished(timeoutMs)) {
        res.timedOut = true;
        proc.kill();
        proc.waitForFinished(1000);
        res.stdErr = QStringLiteral("Command timed out: %1 %2").arg(program, args.join(QLatin1Char(' ')));
        return res;
    }
    res.exitCode = proc.exitCode();
    res.stdOut = QString::fromUtf8(proc.readAllStandardOutput());
    res.stdErr = QString::fromUtf8(proc.readAllStandardError());
    return res;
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
    setBusy(true);
    setLastError(QString());

    const CommandResult unitsRes = runCommand(
        QStringLiteral("systemctl"),
        { QStringLiteral("--user"),
          QStringLiteral("list-units"),
          QStringLiteral("--type=service"),
          QStringLiteral("--all"),
          QStringLiteral("--no-pager"),
          QStringLiteral("--plain"),
          QStringLiteral("--no-legend") });

    const CommandResult filesRes = runCommand(
        QStringLiteral("systemctl"),
        { QStringLiteral("--user"),
          QStringLiteral("list-unit-files"),
          QStringLiteral("--type=service"),
          QStringLiteral("--no-pager"),
          QStringLiteral("--no-legend") });

    if (unitsRes.exitCode != 0 && filesRes.exitCode != 0) {
        const QString err = !unitsRes.stdErr.trimmed().isEmpty()
            ? unitsRes.stdErr.trimmed()
            : filesRes.stdErr.trimmed();
        setLastError(err.isEmpty() ? QStringLiteral("Failed to query systemd --user") : err);
    }

    const QVector<ServiceUnit> loaded = parseListUnitsOutput(unitsRes.stdOut);
    const QMap<QString, QString> files = parseListUnitFilesOutput(filesRes.stdOut);
    QVector<ServiceUnit> merged = mergeUnits(loaded, files);

    const QString iconDir = QStringLiteral("/usr/share/icons/hicolor/128x128/apps");
    const QStringList installedIcons = scanInstalledAppIcons(iconDir);

    for (ServiceUnit &unit : merged) {
        const QString path = findUnitFilePath(unit.unitName);
        unit.fragmentPath = path;
        const QString content = readUnitFileText(path);
        if (unit.description.isEmpty() && !content.isEmpty()) {
            unit.description = extractDescriptionFromUnitFile(content);
        }
        unit.isToy = isToyUnit(unit.unitName, content, installedIcons);
        unit.iconSource = resolveUnitIcon(unit.unitName, unit.isToy, installedIcons, iconDir);
    }

    m_model->setAllServices(merged);
    setStatusMessage(QStringLiteral("%1 toys / %2 services")
                         .arg(m_model->toyCount())
                         .arg(m_model->totalCount()));
    setBusy(false);
    emit refreshCompleted();
}

bool SystemdUserManager::runUnitControlAction(const QString &unitName,
                                              const QString &action,
                                              const QStringList &args)
{
    if (unitName.trimmed().isEmpty()) {
        return false;
    }

    setBusy(true);
    setLastError(QString());

    const CommandResult res = runCommand(QStringLiteral("systemctl"), args);
    const bool ok = (res.exitCode == 0);
    const QString msg = ok
        ? QStringLiteral("%1: %2 succeeded").arg(unitName, action)
        : (res.stdErr.trimmed().isEmpty()
               ? QStringLiteral("%1: %2 failed").arg(unitName, action)
               : res.stdErr.trimmed());

    if (!ok) {
        setLastError(msg);
    }
    setStatusMessage(msg);
    setBusy(false);

    refresh();
    emit serviceActionCompleted(unitName, action, ok, msg);
    return ok;
}

bool SystemdUserManager::startService(const QString &unitName)
{
    return runUnitControlAction(
        unitName,
        QStringLiteral("start"),
        { QStringLiteral("--user"), QStringLiteral("start"), unitName });
}

bool SystemdUserManager::stopService(const QString &unitName)
{
    return runUnitControlAction(
        unitName,
        QStringLiteral("stop"),
        { QStringLiteral("--user"), QStringLiteral("stop"), unitName });
}

bool SystemdUserManager::restartService(const QString &unitName)
{
    return runUnitControlAction(
        unitName,
        QStringLiteral("restart"),
        { QStringLiteral("--user"), QStringLiteral("restart"), unitName });
}

bool SystemdUserManager::setServiceEnabled(const QString &unitName, bool enabled)
{
    const QString action = enabled ? QStringLiteral("enable") : QStringLiteral("disable");
    return runUnitControlAction(
        unitName,
        action,
        { QStringLiteral("--user"), action, unitName });
}

QVariantMap SystemdUserManager::getUnitDetails(const QString &unitName)
{
    if (unitName.trimmed().isEmpty()) {
        return QVariantMap();
    }

    const CommandResult res = runCommand(
        QStringLiteral("systemctl"),
        { QStringLiteral("--user"),
          QStringLiteral("show"),
          unitName,
          QStringLiteral("--property=Id,Description,LoadState,ActiveState,SubState,"
                         "UnitFileState,FragmentPath,ExecStart,MainPID,ActiveEnterTimestamp"),
          QStringLiteral("--no-pager") });

    if (res.exitCode != 0 && res.stdOut.trimmed().isEmpty()) {
        setLastError(res.stdErr.trimmed());
        return QVariantMap();
    }

    return parseShowOutput(res.stdOut);
}

QString SystemdUserManager::getJournalLogs(const QString &unitName, int maxLines)
{
    if (unitName.trimmed().isEmpty()) {
        return QStringLiteral("No journal logs found for this unit.");
    }

    const int lines = qBound(1, maxLines, 500);
    const QString uidArg = QStringLiteral("_UID=%1").arg(static_cast<unsigned long>(::getuid()));
    const QString unitMatchArg = QStringLiteral("_SYSTEMD_USER_UNIT=%1").arg(unitName);

    // Sailfish OS uses SplitMode=none in /etc/systemd/journald.conf, so query
    // the unified journal by _UID and _SYSTEMD_USER_UNIT first.
    const CommandResult primary = runCommand(
        QStringLiteral("journalctl"),
        { uidArg,
          unitMatchArg,
          QStringLiteral("-n"),
          QString::number(lines),
          QStringLiteral("--no-pager") });

    const QString cleanedPrimary = cleanJournalOutput(primary.stdOut);
    if (primary.exitCode == 0
        && cleanedPrimary != QLatin1String("No journal logs found for this unit.")) {
        return cleanedPrimary;
    }

    const CommandResult fallback = runCommand(
        QStringLiteral("journalctl"),
        { QStringLiteral("--user"),
          QStringLiteral("-u"),
          unitName,
          QStringLiteral("-n"),
          QString::number(lines),
          QStringLiteral("--no-pager") });

    return cleanJournalOutput(fallback.stdOut);
}
