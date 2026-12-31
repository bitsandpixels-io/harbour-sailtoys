import QtQuick 2.6
import Sailfish.Silica 1.0

Page {
    id: page
    allowedOrientations: Orientation.All

    property string unitName: ""
    property string displayName: ""
    property string iconSource: "image://theme/icon-m-service-devices"
    property string uiPage: ""
    readonly property bool hasUi: uiPage.length > 0 || (details.hasUi === true)
    property bool isToy: false
    property var details: ({})
    property string journalLogs: ""

    function stateColor(activeState) {
        if (activeState === "active") {
            return "#4caf50"
        }
        if (activeState === "failed") {
            return "#f44336"
        }
        if (activeState === "activating" || activeState === "reloading") {
            return "#ff9800"
        }
        return "#8e8e93"
    }

    function reloadDetails() {
        if (!unitName || unitName.length === 0) {
            return
        }
        systemdManager.getUnitDetails(unitName)
        systemdManager.getJournalLogs(unitName, 80)
    }

    Component.onCompleted: reloadDetails()

    Connections {
        target: systemdManager
        onUnitDetailsLoaded: {
            if (unitName === page.unitName) {
                page.details = details
                if (details.uiPage && details.uiPage.length > 0) {
                    page.uiPage = details.uiPage
                }
            }
        }
        onJournalLogsLoaded: {
            if (unitName === page.unitName) {
                page.journalLogs = logs
            }
        }
        onServiceActionCompleted: {
            if (unitName === page.unitName) {
                page.reloadDetails()
            }
        }
    }

    SilicaFlickable {
        id: flickable
        anchors.fill: parent
        clip: true
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: qsTr("Refresh")
                onClicked: page.reloadDetails()
            }
        }

        Column {
            id: column
            width: parent.width
            spacing: Theme.paddingMedium

            PageHeader {
                title: page.displayName.length > 0 ? page.displayName : page.unitName
            }

            // Header summary
            Item {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                height: Math.max(iconImg.height, summaryCol.height)

                Image {
                    id: iconImg
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.iconSizeLarge
                    height: Theme.iconSizeLarge
                    source: page.iconSource
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }

                Column {
                    id: summaryCol
                    anchors {
                        left: iconImg.right
                        right: parent.right
                        leftMargin: Theme.paddingMedium
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: Theme.paddingSmall / 2

                    Row {
                        spacing: Theme.paddingSmall

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Theme.paddingSmall * 1.2
                            height: Theme.paddingSmall * 1.2
                            radius: width / 2
                            color: page.stateColor(page.details.activeState || "")
                        }

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "%1 (%2)"
                                  .arg(page.details.activeState || "-")
                                  .arg(page.details.subState || "-")
                            font.pixelSize: Theme.fontSizeSmall
                            color: Theme.primaryColor
                        }

                        Rectangle {
                            visible: page.isToy
                            anchors.verticalCenter: parent.verticalCenter
                            width: toyTagLabel.implicitWidth + Theme.paddingSmall * 1.4
                            height: toyTagLabel.implicitHeight + Theme.paddingSmall * 0.5
                            radius: height / 2
                            color: Theme.rgba(Theme.highlightColor, 0.22)
                            border.color: Theme.rgba(Theme.highlightColor, 0.6)
                            border.width: Theme.pixelRatio

                            Label {
                                id: toyTagLabel
                                anchors.centerIn: parent
                                text: qsTr("SailToy")
                                font.pixelSize: Theme.fontSizeTiny
                                color: Theme.highlightColor
                            }
                        }
                    }

                    Label {
                        width: parent.width
                        text: page.unitName
                        font.pixelSize: Theme.fontSizeSmall
                        color: Theme.highlightColor
                        wrapMode: Text.WrapAnywhere
                    }

                    Label {
                        width: parent.width
                        visible: text.length > 0
                        text: page.details.description || ""
                        font.pixelSize: Theme.fontSizeExtraSmall
                        color: Theme.secondaryColor
                        wrapMode: Text.Wrap
                    }
                }
            }

            // Service control buttons row
            Row {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingSmall

                Button {
                    id: startButton
                    width: (parent.width - 2 * Theme.paddingSmall) / 3
                    text: qsTr("Start")
                    enabled: (page.details.activeState || "") !== "active"
                    onClicked: systemdManager.startService(page.unitName)
                }

                Button {
                    id: stopButton
                    width: (parent.width - 2 * Theme.paddingSmall) / 3
                    text: qsTr("Stop")
                    enabled: {
                        var st = page.details.activeState || ""
                        return st === "active" || st === "activating" || st === "reloading"
                    }
                    onClicked: systemdManager.stopService(page.unitName)
                }

                Button {
                    id: restartButton
                    width: (parent.width - 2 * Theme.paddingSmall) / 3
                    text: qsTr("Restart")
                    onClicked: systemdManager.restartService(page.unitName)
                }
            }

            Button {
                id: openToyButton
                objectName: "openToyButton"
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: page.hasUi
                text: qsTr("Open")
                onClicked: appWindow.openToyPage(
                    page.uiPage.length > 0 ? page.uiPage : (page.details.uiPage || "")
                )
            }

            TextSwitch {
                id: autoStartSwitch
                text: qsTr("Automatic start on login")
                description: (page.details.unitFileState || "").length > 0
                             ? qsTr("Unit file state: %1").arg(page.details.unitFileState)
                             : ""
                automaticCheck: false
                checked: (page.details.unitFileState || "") === "enabled"
                enabled: {
                    var s = page.details.unitFileState || ""
                    return s === "enabled" || s === "disabled"
                }
                onClicked: systemdManager.setServiceEnabled(page.unitName, !checked)
            }

            SectionHeader {
                text: qsTr("Details")
            }

            DetailItem {
                label: qsTr("Active / Sub State")
                value: "%1 / %2"
                       .arg(page.details.activeState || "-")
                       .arg(page.details.subState || "-")
            }

            DetailItem {
                label: qsTr("Unit File State")
                value: page.details.unitFileState || "-"
            }

            DetailItem {
                label: qsTr("Main PID")
                value: (page.details.mainPid && Number(page.details.mainPid) > 0)
                       ? String(page.details.mainPid)
                       : "-"
            }

            DetailItem {
                label: qsTr("Active Since")
                value: (page.details.activeSince || "").length > 0
                       ? page.details.activeSince
                       : "-"
            }

            DetailItem {
                label: qsTr("ExecStart")
                value: (page.details.execStart || "").length > 0
                       ? page.details.execStart
                       : "-"
            }

            DetailItem {
                label: qsTr("Unit File Path")
                value: (page.details.fragmentPath || "").length > 0
                       ? page.details.fragmentPath
                       : "-"
            }

            SectionHeader {
                text: qsTr("Journal Logs")
            }

            Button {
                id: refreshLogsButton
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Refresh logs")
                onClicked: systemdManager.getJournalLogs(page.unitName, 80)
            }

            TextArea {
                id: logsArea
                width: parent.width
                readOnly: true
                font.family: "monospace"
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                wrapMode: TextEdit.Wrap
                text: page.journalLogs.length > 0
                      ? page.journalLogs
                      : qsTr("No journal logs found for this unit.")
            }
        }

        VerticalScrollDecorator { }
    }
}
