import QtQuick 2.6
import Sailfish.Silica 1.0
import Sailfish.Share 1.0
import harbour.sailtoys.snapshare 1.0

Page {
    id: page
    objectName: "snapShareToyPage"
    allowedOrientations: Orientation.All

    SnapShareController {
        id: appController
        active: Qt.application.active && page.status === PageStatus.Active
    }

    ShareAction {
        id: directShareAction
        title: qsTr("Share photo")
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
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

            SectionHeader {
                text: qsTr("systemd --user Daemon")
            }

            DetailItem {
                label: qsTr("Service")
                value: appController.daemonRunning ? qsTr("Running") : qsTr("Stopped")
            }

            DetailItem {
                label: qsTr("Watched folders")
                value: appController.watchedDirs.join("\n")
            }

            DetailItem {
                label: qsTr("Status")
                value: appController.statusMessage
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

            TextSwitch {
                text: qsTr("Start automatically on login")
                description: qsTr("Enables harbour-sailtoys-snapshare-daemon.service in user-session.target")
                checked: appController.serviceEnabled
                onClicked: appController.setServiceEnabled(!appController.serviceEnabled)
            }

            TextSwitch {
                text: qsTr("Also watch Screenshots")
                description: qsTr("Watch ~/Pictures/Screenshots in addition to ~/Pictures/Camera")
                checked: appController.watchScreenshots
                enabled: appController.daemonRunning
                onClicked: appController.setWatchScreenshots(!appController.watchScreenshots)
            }

            SectionHeader {
                text: qsTr("UI Trigger Mode")
            }

            ComboBox {
                label: qsTr("Trigger")
                enabled: appController.daemonRunning
                currentIndex: {
                    if (appController.mode === "notification") return 1
                    if (appController.mode === "both") return 2
                    return 0
                }
                menu: ContextMenu {
                    MenuItem {
                        text: qsTr("Floating Overlay (CATEGORY=notification)")
                        onClicked: appController.setMode("overlay")
                    }
                    MenuItem {
                        text: qsTr("System Notification (Nemo.Notifications)")
                        onClicked: appController.setMode("notification")
                    }
                    MenuItem {
                        text: qsTr("Both Overlay & Notification")
                        onClicked: appController.setMode("both")
                    }
                }
            }

            SectionHeader {
                text: qsTr("Last Captured Photo")
            }

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(page.width - Theme.horizontalPageMargin * 2, Theme.itemSizeHuge * 2.5)
                height: width * 0.75
                visible: appController.lastPhotoPath.length > 0
                source: (Qt.application.active && appController.lastPhotoPath.length > 0)
                        ? ("file://" + appController.lastPhotoPath)
                        : ""
                sourceSize.width: Math.round(width)
                sourceSize.height: Math.round(height)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.WrapAnywhere
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: appController.lastPhotoPath.length > 0
                      ? appController.lastPhotoPath
                      : qsTr("No photo captured yet. Tap 'Simulate Photo' or take a picture.")
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.paddingMedium
                visible: appController.lastPhotoPath.length > 0

                Button {
                    text: qsTr("Share via Sailfish.Share")
                    onClicked: {
                        directShareAction.resources = [ appController.lastPhotoPath ]
                        directShareAction.mimeType = appController.lastMimeType
                        directShareAction.trigger()
                    }
                }

                Button {
                    text: qsTr("Dismiss Overlay")
                    visible: appController.overlayVisible
                    onClicked: appController.dismissOverlay()
                }
            }

            DetailItem {
                label: qsTr("Shares triggered")
                value: String(appController.shareCount)
            }
        }

        VerticalScrollDecorator {}
    }
}
