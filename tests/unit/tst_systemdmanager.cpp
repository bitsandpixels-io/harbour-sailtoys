#include <QtTest/QtTest>

#include "ServiceModel.h"
#include "SystemdUserManager.h"

#include <QSignalSpy>

class SystemdManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesListUnitsOutput()
    {
        const QString sample = QStringLiteral(
            "  dbus.service                               loaded active   running   D-Bus User Message Bus\n"
            "\u25CF harbour-sailtoys-snapshare-daemon.service  loaded active   running   SnapShare photo watcher\n"
            "  broken.service                             loaded failed   failed    Broken Test Service\n"
            "  user-session.target                        loaded active   active    User Session\n"
            "  malformed-line\n"
        );

        const QVector<ServiceUnit> units = SystemdUserManager::parseListUnitsOutput(sample);
        QCOMPARE(units.size(), 3);

        QCOMPARE(units.at(0).unitName, QStringLiteral("dbus.service"));
        QCOMPARE(units.at(0).displayName, QStringLiteral("dbus"));
        QCOMPARE(units.at(0).loadState, QStringLiteral("loaded"));
        QCOMPARE(units.at(0).activeState, QStringLiteral("active"));
        QCOMPARE(units.at(0).subState, QStringLiteral("running"));
        QCOMPARE(units.at(0).description, QStringLiteral("D-Bus User Message Bus"));
        QVERIFY(units.at(0).isActive());

        QCOMPARE(units.at(1).unitName, QStringLiteral("harbour-sailtoys-snapshare-daemon.service"));
        QCOMPARE(units.at(1).displayName, QStringLiteral("snapshare-daemon"));
        QCOMPARE(units.at(1).description, QStringLiteral("SnapShare photo watcher"));

        QCOMPARE(units.at(2).unitName, QStringLiteral("broken.service"));
        QCOMPARE(units.at(2).activeState, QStringLiteral("failed"));
        QVERIFY(!units.at(2).isActive());
    }

    void parsesListUnitFilesAndIgnoresTemplates()
    {
        const QString sample = QStringLiteral(
            "harbour-sailtoys-testdummy.service   enabled   enabled\n"
            "snapshare-daemon.service             disabled\n"
            "worker@.service                      static\n"
            "worker@alpha.service                 enabled\n"
            "dbus.socket                          static\n"
        );

        const QMap<QString, QString> files = SystemdUserManager::parseListUnitFilesOutput(sample);
        QCOMPARE(files.size(), 3);
        QCOMPARE(files.value(QStringLiteral("harbour-sailtoys-testdummy.service")), QStringLiteral("enabled"));
        QCOMPARE(files.value(QStringLiteral("snapshare-daemon.service")), QStringLiteral("disabled"));
        QCOMPARE(files.value(QStringLiteral("worker@alpha.service")), QStringLiteral("enabled"));
        QVERIFY(!files.contains(QStringLiteral("worker@.service")));
        QVERIFY(!files.contains(QStringLiteral("dbus.socket")));
    }

    void mergesLoadedUnitsAndUnloadedUnitFiles()
    {
        const QVector<ServiceUnit> loaded = SystemdUserManager::parseListUnitsOutput(
            QStringLiteral("dbus.service loaded active running D-Bus Message Bus\n")
        );
        const QMap<QString, QString> files = SystemdUserManager::parseListUnitFilesOutput(
            QStringLiteral(
                "dbus.service static\n"
                "harbour-sailtoys-testdummy.service disabled\n"
            )
        );

        const QVector<ServiceUnit> merged = SystemdUserManager::mergeUnits(loaded, files);
        QCOMPARE(merged.size(), 2);

        QCOMPARE(merged.at(0).unitName, QStringLiteral("dbus.service"));
        QCOMPARE(merged.at(0).unitFileState, QStringLiteral("static"));
        QCOMPARE(merged.at(0).activeState, QStringLiteral("active"));

        QCOMPARE(merged.at(1).unitName, QStringLiteral("harbour-sailtoys-testdummy.service"));
        QCOMPARE(merged.at(1).displayName, QStringLiteral("testdummy"));
        QCOMPARE(merged.at(1).unitFileState, QStringLiteral("disabled"));
        QCOMPARE(merged.at(1).activeState, QStringLiteral("inactive"));
        QCOMPARE(merged.at(1).subState, QStringLiteral("dead"));
    }

    void parsesShowOutput()
    {
        const QString showOut = QStringLiteral(
            "Id=harbour-sailtoys-testdummy.service\n"
            "Description=SailToys Dummy Service\n"
            "LoadState=loaded\n"
            "ActiveState=active\n"
            "SubState=running\n"
            "UnitFileState=enabled\n"
            "FragmentPath=/home/defaultuser/.config/systemd/user/harbour-sailtoys-testdummy.service\n"
            "ExecStart={ path=/bin/sh ; argv[]=/bin/sh -c 'echo hello' ; ignore_errors=no ; start_time=[n/a] }\n"
            "MainPID=4321\n"
            "ActiveEnterTimestamp=Wed 2026-12-30 16:45:00 UTC\n"
        );

        const QVariantMap details = SystemdUserManager::parseShowOutput(showOut);
        QCOMPARE(details.value(QStringLiteral("id")).toString(),
                 QStringLiteral("harbour-sailtoys-testdummy.service"));
        QCOMPARE(details.value(QStringLiteral("description")).toString(),
                 QStringLiteral("SailToys Dummy Service"));
        QCOMPARE(details.value(QStringLiteral("loadState")).toString(), QStringLiteral("loaded"));
        QCOMPARE(details.value(QStringLiteral("activeState")).toString(), QStringLiteral("active"));
        QCOMPARE(details.value(QStringLiteral("subState")).toString(), QStringLiteral("running"));
        QCOMPARE(details.value(QStringLiteral("unitFileState")).toString(), QStringLiteral("enabled"));
        QCOMPARE(details.value(QStringLiteral("fragmentPath")).toString(),
                 QStringLiteral("/home/defaultuser/.config/systemd/user/harbour-sailtoys-testdummy.service"));
        QCOMPARE(details.value(QStringLiteral("execStart")).toString(),
                 QStringLiteral("/bin/sh -c 'echo hello'"));
        QCOMPARE(details.value(QStringLiteral("mainPid")).toInt(), 4321);
        QCOMPARE(details.value(QStringLiteral("activeSince")).toString(),
                 QStringLiteral("Wed 2026-12-30 16:45:00 UTC"));
        QCOMPARE(details.value(QStringLiteral("canToggleEnable")).toBool(), true);

        const QVariantMap staticDetails = SystemdUserManager::parseShowOutput(
            QStringLiteral("Id=dbus.service\nUnitFileState=static\nMainPID=0\n")
        );
        QCOMPARE(staticDetails.value(QStringLiteral("canToggleEnable")).toBool(), false);
        QCOMPARE(staticDetails.value(QStringLiteral("mainPid")).toInt(), 0);
    }

    void detectsToyUnitsAndResolvesIcons()
    {
        const QStringList icons = {
            QStringLiteral("harbour-sailtoys.png"),
            QStringLiteral("harbour-sailtoys-snapshare.png"),
            QStringLiteral("mytoy.png")
        };

        // Prefix match
        QVERIFY(SystemdUserManager::isToyUnit(QStringLiteral("harbour-sailtoys-testdummy.service")));
        // Snapshare substring match
        QVERIFY(SystemdUserManager::isToyUnit(QStringLiteral("snapshare-daemon.service")));
        // X-SailToys marker inside unit file
        QVERIFY(SystemdUserManager::isToyUnit(
            QStringLiteral("custom-tool.service"),
            QStringLiteral("[Unit]\nDescription=Custom\nX-SailToys=true\n")));
        // Unrelated services matching an icon name are NOT automatically toys
        QVERIFY(!SystemdUserManager::isToyUnit(
            QStringLiteral("mytoy-daemon.service"), QString(), icons));
        QVERIFY(!SystemdUserManager::isToyUnit(
            QStringLiteral("harbour-sailtoys-ui.service"), QString(), icons));

        // Regular system user service is not a toy
        QVERIFY(!SystemdUserManager::isToyUnit(
            QStringLiteral("pulseaudio.service"), QStringLiteral("[Unit]\nDescription=Sound\n"), icons));
        QVERIFY(!SystemdUserManager::isToyUnit(
            QStringLiteral("harbour-sailtoys.service"), QString(), icons));

        // Icon resolution
        QCOMPARE(
            SystemdUserManager::resolveUnitIcon(
                QStringLiteral("harbour-sailtoys-snapshare-daemon.service"),
                true,
                icons,
                QStringLiteral("/usr/share/icons/hicolor/128x128/apps")),
            QStringLiteral("file:///usr/share/icons/hicolor/128x128/apps/harbour-sailtoys-snapshare.png"));

        QCOMPARE(
            SystemdUserManager::resolveUnitIcon(
                QStringLiteral("harbour-sailtoys-testdummy.service"),
                true,
                icons,
                QStringLiteral("/usr/share/icons/hicolor/128x128/apps")),
            QStringLiteral("image://theme/icon-m-developer-mode"));

        QCOMPARE(
            SystemdUserManager::resolveUnitIcon(
                QStringLiteral("pulseaudio.service"),
                false,
                icons,
                QStringLiteral("/usr/share/icons/hicolor/128x128/apps")),
            QStringLiteral("image://theme/icon-m-service-devices"));
    }

    void sortsToysFirstAndFiltersByModeAndSearch()
    {
        ServiceUnit alphaRegular;
        alphaRegular.unitName = QStringLiteral("alpha.service");
        alphaRegular.displayName = QStringLiteral("alpha");
        alphaRegular.description = QStringLiteral("Alpha background service");
        alphaRegular.isToy = false;

        ServiceUnit zebraToy;
        zebraToy.unitName = QStringLiteral("harbour-sailtoys-zebra.service");
        zebraToy.displayName = QStringLiteral("zebra");
        zebraToy.description = QStringLiteral("Zebra SailToy");
        zebraToy.isToy = true;

        ServiceUnit betaToy;
        betaToy.unitName = QStringLiteral("harbour-sailtoys-beta.service");
        betaToy.displayName = QStringLiteral("beta");
        betaToy.description = QStringLiteral("Beta photo helper");
        betaToy.isToy = true;

        ServiceUnit dbusRegular;
        dbusRegular.unitName = QStringLiteral("dbus.service");
        dbusRegular.displayName = QStringLiteral("dbus");
        dbusRegular.description = QStringLiteral("Message bus");
        dbusRegular.isToy = false;

        ServiceModel model;
        QSignalSpy countSpy(&model, SIGNAL(countChanged()));
        QSignalSpy statsSpy(&model, SIGNAL(statsChanged()));

        alphaRegular.activeState = QStringLiteral("failed");
        betaToy.activeState = QStringLiteral("active");
        zebraToy.activeState = QStringLiteral("failed");

        model.setAllServices({ alphaRegular, zebraToy, dbusRegular, betaToy });
        QCOMPARE(model.totalCount(), 4);
        QCOMPARE(model.toyCount(), 2);
        QCOMPARE(model.runningToyCount(), 1);
        QCOMPARE(model.errorToyCount(), 1);
        // SailToys strictly displays only SailToys services
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(countSpy.count(), 1);
        QCOMPARE(statsSpy.count(), 1);

        // Toys sorted alphabetically (beta, zebra); non-toy units are hidden
        QCOMPARE(model.get(0).value(QStringLiteral("unitName")).toString(),
                 QStringLiteral("harbour-sailtoys-beta.service"));
        QCOMPARE(model.get(1).value(QStringLiteral("unitName")).toString(),
                 QStringLiteral("harbour-sailtoys-zebra.service"));

        // Search query matches description case-insensitively
        model.setSearchQuery(QStringLiteral("PHOTO"));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.get(0).value(QStringLiteral("unitName")).toString(),
                 QStringLiteral("harbour-sailtoys-beta.service"));

        // Even with filterMode="all", non-toy services remain hidden
        model.setFilterMode(QStringLiteral("all"));
        QCOMPARE(model.rowCount(), 1);

        // Clear search -> both toys visible again
        model.setSearchQuery(QString());
        QCOMPARE(model.rowCount(), 2);
    }

    void cleansJournalOutput()
    {
        QCOMPARE(
            SystemdUserManager::cleanJournalOutput(
                QStringLiteral("-- Logs begin at Wed 2026-12-30 --\n-- No entries --\n")),
            QStringLiteral("No journal logs found for this unit."));

        QCOMPARE(
            SystemdUserManager::cleanJournalOutput(
                QStringLiteral("No journal files were found.\n")),
            QStringLiteral("No journal logs found for this unit."));

        const QString cleaned = SystemdUserManager::cleanJournalOutput(
            QStringLiteral("-- Logs begin at Wed 2026-12-30 --\n"
                           "Dec 30 16:45:01 Sailfish sh[123]: SAILTOYS_MARKER_OK\n"
                           "\n"
                           "Dec 30 16:45:02 Sailfish sh[123]: running\n")
        );
        QCOMPARE(cleaned,
                 QStringLiteral("Dec 30 16:45:01 Sailfish sh[123]: SAILTOYS_MARKER_OK\n"
                                "Dec 30 16:45:02 Sailfish sh[123]: running"));
    }

    void updatesServiceModelIncrementallyWithoutReset()
    {
        ServiceUnit toyUnit;
        toyUnit.unitName = QStringLiteral("harbour-sailtoys-alpha.service");
        toyUnit.displayName = QStringLiteral("alpha");
        toyUnit.description = QStringLiteral("Alpha Toy");
        toyUnit.loadState = QStringLiteral("loaded");
        toyUnit.activeState = QStringLiteral("active");
        toyUnit.subState = QStringLiteral("running");
        toyUnit.unitFileState = QStringLiteral("enabled");
        toyUnit.isToy = true;

        ServiceUnit regularUnit;
        regularUnit.unitName = QStringLiteral("dbus.service");
        regularUnit.displayName = QStringLiteral("dbus");
        regularUnit.description = QStringLiteral("Message Bus");
        regularUnit.loadState = QStringLiteral("loaded");
        regularUnit.activeState = QStringLiteral("active");
        regularUnit.subState = QStringLiteral("running");
        regularUnit.unitFileState = QStringLiteral("static");
        regularUnit.isToy = false;

        ServiceModel model;
        QSignalSpy resetSpy(&model, SIGNAL(modelReset()));
        QSignalSpy dataChangedSpy(&model, SIGNAL(dataChanged(QModelIndex,QModelIndex,QVector<int>)));
        QSignalSpy countSpy(&model, SIGNAL(countChanged()));

        // Initial population -> resets model once
        model.setAllServices({ regularUnit, toyUnit });
        QCOMPARE(resetSpy.count(), 1);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(countSpy.count(), 1);

        // Identical update -> neither modelReset nor dataChanged nor countChanged
        model.setAllServices({ regularUnit, toyUnit });
        QCOMPARE(resetSpy.count(), 1);
        QCOMPARE(dataChangedSpy.count(), 0);
        QCOMPARE(countSpy.count(), 1);

        // Only state of toyUnit changes (row 0 since toys sort first) -> dataChanged only, no reset
        toyUnit.activeState = QStringLiteral("inactive");
        toyUnit.subState = QStringLiteral("dead");
        model.setAllServices({ regularUnit, toyUnit });
        QCOMPARE(resetSpy.count(), 1);
        QCOMPARE(dataChangedSpy.count(), 1);
        QCOMPARE(countSpy.count(), 1);
        const QModelIndex changedTopLeft = dataChangedSpy.at(0).at(0).toModelIndex();
        QCOMPARE(changedTopLeft.row(), 0);
        QCOMPARE(model.get(0).value(QStringLiteral("activeState")).toString(),
                 QStringLiteral("inactive"));

        // Adding a new toy changes visible membership -> triggers modelReset and countChanged
        ServiceUnit addedToy;
        addedToy.unitName = QStringLiteral("harbour-sailtoys-gamma.service");
        addedToy.displayName = QStringLiteral("gamma");
        addedToy.activeState = QStringLiteral("active");
        addedToy.subState = QStringLiteral("running");
        addedToy.isToy = true;
        model.setAllServices({ regularUnit, toyUnit, addedToy });
        QCOMPARE(resetSpy.count(), 2);
        QCOMPARE(countSpy.count(), 2);
        QCOMPARE(model.rowCount(), 2);
    }

    void convertsDBusStructsAndBuildsUnitDetails()
    {
        SystemdUnitInfo serviceInfo;
        serviceInfo.id = QStringLiteral("harbour-sailtoys-testdummy.service");
        serviceInfo.description = QStringLiteral("Dummy Service");
        serviceInfo.loadState = QStringLiteral("loaded");
        serviceInfo.activeState = QStringLiteral("active");
        serviceInfo.subState = QStringLiteral("running");

        SystemdUnitInfo socketInfo;
        socketInfo.id = QStringLiteral("dbus.socket");
        socketInfo.loadState = QStringLiteral("loaded");
        socketInfo.activeState = QStringLiteral("active");
        socketInfo.subState = QStringLiteral("listening");

        const QVector<ServiceUnit> units =
            SystemdUserManager::unitsFromDBus({ serviceInfo, socketInfo });
        QCOMPARE(units.size(), 1);
        QCOMPARE(units.at(0).unitName, QStringLiteral("harbour-sailtoys-testdummy.service"));
        QCOMPARE(units.at(0).displayName, QStringLiteral("testdummy"));

        SystemdUnitFileInfo file1{
            QStringLiteral("/home/defaultuser/.config/systemd/user/harbour-sailtoys-testdummy.service"),
            QStringLiteral("enabled")
        };
        SystemdUnitFileInfo templateFile{
            QStringLiteral("/usr/lib/systemd/user/worker@.service"),
            QStringLiteral("static")
        };
        QMap<QString, QString> fragmentPaths;
        const QMap<QString, QString> unitFiles =
            SystemdUserManager::unitFilesFromDBus({ file1, templateFile }, &fragmentPaths);
        QCOMPARE(unitFiles.size(), 1);
        QCOMPARE(unitFiles.value(QStringLiteral("harbour-sailtoys-testdummy.service")),
                 QStringLiteral("enabled"));
        QCOMPARE(fragmentPaths.value(QStringLiteral("harbour-sailtoys-testdummy.service")),
                 QStringLiteral("/home/defaultuser/.config/systemd/user/harbour-sailtoys-testdummy.service"));

        SystemdExecStartEntry execEntry;
        execEntry.path = QStringLiteral("/bin/sh");
        execEntry.argv = QStringList{ QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("echo ok") };

        QVariantMap unitProps;
        unitProps.insert(QStringLiteral("Id"), QStringLiteral("harbour-sailtoys-testdummy.service"));
        unitProps.insert(QStringLiteral("Description"), QStringLiteral("Dummy Service"));
        unitProps.insert(QStringLiteral("LoadState"), QStringLiteral("loaded"));
        unitProps.insert(QStringLiteral("ActiveState"), QStringLiteral("active"));
        unitProps.insert(QStringLiteral("SubState"), QStringLiteral("running"));
        unitProps.insert(QStringLiteral("UnitFileState"), QStringLiteral("enabled"));
        unitProps.insert(QStringLiteral("FragmentPath"),
                         QStringLiteral("/home/defaultuser/.config/systemd/user/harbour-sailtoys-testdummy.service"));
        unitProps.insert(QStringLiteral("ActiveEnterTimestamp"), static_cast<quint64>(1798643528028916ULL));

        QVariantMap serviceProps;
        serviceProps.insert(QStringLiteral("MainPID"), static_cast<uint>(4321));
        serviceProps.insert(QStringLiteral("ExecStart"),
                            QVariant::fromValue(QList<SystemdExecStartEntry>{ execEntry }));

        const QVariantMap details = SystemdUserManager::buildUnitDetailsMap(unitProps, serviceProps);
        QCOMPARE(details.value(QStringLiteral("id")).toString(),
                 QStringLiteral("harbour-sailtoys-testdummy.service"));
        QCOMPARE(details.value(QStringLiteral("execStart")).toString(),
                 QStringLiteral("/bin/sh -c echo ok"));
        QCOMPARE(details.value(QStringLiteral("mainPid")).toInt(), 4321);
        QVERIFY(!details.value(QStringLiteral("activeSince")).toString().isEmpty());
        QCOMPARE(details.value(QStringLiteral("canToggleEnable")).toBool(), true);

        unitProps.insert(QStringLiteral("UnitFileState"), QStringLiteral("static"));
        unitProps.insert(QStringLiteral("ActiveEnterTimestamp"), static_cast<quint64>(0));
        serviceProps.insert(QStringLiteral("MainPID"), static_cast<uint>(0));
        const QVariantMap inactiveDetails =
            SystemdUserManager::buildUnitDetailsMap(unitProps, serviceProps);
        QCOMPARE(inactiveDetails.value(QStringLiteral("canToggleEnable")).toBool(), false);
        QCOMPARE(inactiveDetails.value(QStringLiteral("activeSince")).toString(), QString());
        QCOMPARE(inactiveDetails.value(QStringLiteral("mainPid")).toInt(), 0);
    }

    void gatesDBusSignalRefreshesWhileAppInactive()
    {
        SystemdUserManager manager;
        QSignalSpy activeSpy(&manager, SIGNAL(appActiveChanged()));

        QCOMPARE(manager.appActive(), true);
        QCOMPARE(manager.pendingRefresh(), false);

        manager.setAppActive(false);
        QCOMPARE(activeSpy.count(), 1);
        QCOMPARE(manager.appActive(), false);

        // Simulate D-Bus UnitFilesChanged while app is minimized / screen off
        QVERIFY(QMetaObject::invokeMethod(&manager, "onUnitFilesChanged", Qt::DirectConnection));
        QCOMPARE(manager.metadataDirty(), true);
        QCOMPARE(manager.pendingRefresh(), true);
        QCOMPARE(manager.busy(), false);

        // Resuming app clears pendingRefresh and triggers async refresh
        manager.setAppActive(true);
        QCOMPARE(activeSpy.count(), 2);
        QCOMPARE(manager.appActive(), true);
        QCOMPARE(manager.pendingRefresh(), false);
    }

    void resolvesEmbeddedToyPages()
    {
        QVERIFY(SystemdUserManager::defaultToyDirs().contains(
            QStringLiteral("/usr/share/harbour-sailtoys/toys")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString toysRoot = dir.path();

        auto writeFile = [&toysRoot](const QString &relPath, const QString &text) -> QString {
            const QString fullPath = QDir(toysRoot).filePath(relPath);
            if (!QDir().mkpath(QFileInfo(fullPath).absolutePath())) {
                return QString();
            }
            QFile f(fullPath);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                return QString();
            }
            f.write(text.toUtf8());
            f.close();
            return fullPath;
        };

        const QString snapPage = writeFile(
            QStringLiteral("snapshare/SnapSharePage.qml"),
            QStringLiteral("import QtQuick 2.6\nItem {}\n"));
        QVERIFY(!snapPage.isEmpty());
        const QString convMainPage = writeFile(
            QStringLiteral("convtoy/MainPage.qml"),
            QStringLiteral("import QtQuick 2.6\nItem {}\n"));
        QVERIFY(!convMainPage.isEmpty());
        const QString singlePage = writeFile(
            QStringLiteral("singletoy.qml"),
            QStringLiteral("import QtQuick 2.6\nItem {}\n"));
        QVERIFY(!singlePage.isEmpty());
        QVERIFY(!writeFile(QStringLiteral("notqml.txt"), QStringLiteral("ignored")).isEmpty());

        // Explicit X-SailToys-Page relative path in unit file
        const QString explicitRelUnit = QStringLiteral(
            "[Unit]\nDescription=SnapShare\nX-SailToys=true\nX-SailToys-Page=snapshare/SnapSharePage.qml\n");
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("harbour-sailtoys-snapshare-daemon.service"),
                     explicitRelUnit,
                     QStringList{ toysRoot }),
                 QUrl::fromLocalFile(snapPage).toString());

        // Explicit X-SailToys-Page absolute path in unit file
        const QString explicitAbsUnit = QStringLiteral(
            "[Unit]\nDescription=SnapShare\nX-SailToys-Page=%1\n").arg(snapPage);
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("custom-toy.service"),
                     explicitAbsUnit,
                     QStringList{ toysRoot }),
                 QUrl::fromLocalFile(snapPage).toString());

        // Rejects traversal and non-QML targets
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("bad.service"),
                     QStringLiteral("[Unit]\nX-SailToys-Page=../snapshare/SnapSharePage.qml\n"),
                     QStringList{ toysRoot }),
                 QString());
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("bad.service"),
                     QStringLiteral("[Unit]\nX-SailToys-Page=notqml.txt\n"),
                     QStringList{ toysRoot }),
                 QString());

        // Convention discovery: <cand>/MainPage.qml and <cand>.qml
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("harbour-sailtoys-convtoy-daemon.service"),
                     QString(),
                     QStringList{ toysRoot }),
                 QUrl::fromLocalFile(convMainPage).toString());
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("harbour-sailtoys-singletoy.service"),
                     QString(),
                     QStringList{ toysRoot }),
                 QUrl::fromLocalFile(singlePage).toString());

        // Never resolves a page for harbour-sailtoys itself or missing toys
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("harbour-sailtoys.service"),
                     QString(),
                     QStringList{ toysRoot }),
                 QString());
        QCOMPARE(SystemdUserManager::resolveToyPage(
                     QStringLiteral("unknown-service.service"),
                     QString(),
                     QStringList{ toysRoot }),
                 QString());
    }
};

QTEST_MAIN(SystemdManagerTest)
#include "tst_systemdmanager.moc"
