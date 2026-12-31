import QtQuick 2.6
import Sailfish.Silica 1.0
import harbour.sailtoys.snapshare 1.0

Page {
    id: page
    objectName: "snapShareToyPage"
    allowedOrientations: Orientation.All

    SnapShareController {
        id: appController
        active: Qt.application.active
                && pageStack.currentPage !== null
                && (pageStack.currentPage === page
                    || pageStack.currentPage.objectName === "snapShareConfigurePage")
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: qsTr("About")
                onClicked: pageStack.push(Qt.resolvedUrl("SnapShareAboutPage.qml"))
            }
            MenuItem {
                text: qsTr("Configure")
                onClicked: pageStack.push(Qt.resolvedUrl("SnapShareConfigurePage.qml"), {
                    controller: appController
                })
            }
            MenuItem {
                text: qsTr("Refresh status")
                onClicked: appController.refresh()
            }
            MenuItem {
                text: appController.daemonRunning ? qsTr("Stop daemon") : qsTr("Start daemon")
                onClicked: {
                    if (appController.daemonRunning) {
                        appController.stopDaemon()
                    } else {
                        appController.startDaemon()
                    }
                }
            }
        }

        Column {
            id: column
            width: page.width
            spacing: Theme.paddingMedium

            PageHeader {
                title: qsTr("SnapShare")
            }

            DetailItem {
                label: qsTr("Status")
                value: appController.daemonRunning ? qsTr("Running") : qsTr("Stopped")
            }

            DetailItem {
                label: qsTr("Watched folders")
                value: appController.watchedDirs.length > 0
                       ? appController.watchedDirs.join("\n")
                       : qsTr("None")
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.paddingMedium

                Button {
                    text: appController.daemonRunning ? qsTr("Stop Daemon") : qsTr("Start Daemon")
                    onClicked: {
                        if (appController.daemonRunning) {
                            appController.stopDaemon()
                        } else {
                            appController.startDaemon()
                        }
                    }
                }

                Button {
                    text: qsTr("Simulate Photo")
                    onClicked: appController.simulateNewPhoto()
                }
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Dismiss Overlay")
                visible: appController.overlayVisible
                onClicked: appController.dismissOverlay()
            }

            TextSwitch {
                text: qsTr("Start automatically on login")
                description: qsTr("Starts SnapShare automatically in the background when you log in")
                checked: appController.serviceEnabled
                onClicked: appController.setServiceEnabled(!appController.serviceEnabled)
            }

            SectionHeader {
                text: qsTr("Mode")
            }

            ComboBox {
                label: qsTr("Trigger")
                currentIndex: {
                    if (appController.mode === "notification") return 1
                    if (appController.mode === "both") return 2
                    return 0
                }
                menu: ContextMenu {
                    MenuItem {
                        text: qsTr("Floating Overlay")
                        onClicked: appController.setMode("overlay")
                    }
                    MenuItem {
                        text: qsTr("System Notification")
                        onClicked: appController.setMode("notification")
                    }
                    MenuItem {
                        text: qsTr("Both")
                        onClicked: appController.setMode("both")
                    }
                }
            }
        }

        VerticalScrollDecorator {}
    }
}
