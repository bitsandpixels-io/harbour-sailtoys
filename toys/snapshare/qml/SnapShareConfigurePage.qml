import QtQuick 2.6
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0

Page {
    id: page
    objectName: "snapShareConfigurePage"
    allowedOrientations: Orientation.All

    property var controller

    function isWatched(dirPath, watchedList) {
        if (!watchedList) {
            return false
        }
        return watchedList.indexOf(dirPath) !== -1
    }

    function openFolderPicker() {
        if (page.controller) {
            page.controller.clearError()
        }
        var dialog = pageStack.push(folderPickerComponent, {
            title: qsTr("Select folder"),
            path: StandardPaths.home
        })
        dialog.accepted.connect(function() {
            if (dialog.selectedPath && dialog.selectedPath.length > 0 && page.controller) {
                page.controller.addWatchedDir(dialog.selectedPath)
            }
        })
    }

    onStatusChanged: {
        if (status === PageStatus.Inactive && page.controller) {
            page.controller.clearError()
        }
    }

    Component {
        id: folderPickerComponent
        FolderPickerDialog { }
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: qsTr("Reset to default")
                onClicked: {
                    if (page.controller) {
                        page.controller.resetWatchedDirs()
                    }
                }
            }
            MenuItem {
                text: qsTr("Add folder")
                onClicked: page.openFolderPicker()
            }
        }

        Column {
            id: column
            width: page.width
            spacing: Theme.paddingSmall

            PageHeader {
                title: qsTr("Configure SnapShare")
            }

            SectionHeader {
                text: qsTr("Quick folders")
            }

            TextSwitch {
                text: qsTr("Camera")
                description: page.controller ? page.controller.defaultCameraDir : ""
                automaticCheck: false
                checked: page.controller ? page.isWatched(page.controller.defaultCameraDir, page.controller.watchedDirs) : false
                onClicked: {
                    if (!page.controller) {
                        return
                    }
                    if (checked) {
                        page.controller.removeWatchedDir(page.controller.defaultCameraDir)
                    } else {
                        page.controller.addWatchedDir(page.controller.defaultCameraDir)
                    }
                }
            }

            TextSwitch {
                text: qsTr("Screenshots")
                description: page.controller ? page.controller.defaultScreenshotsDir : ""
                automaticCheck: false
                checked: page.controller ? page.isWatched(page.controller.defaultScreenshotsDir, page.controller.watchedDirs) : false
                onClicked: {
                    if (!page.controller) {
                        return
                    }
                    if (checked) {
                        page.controller.removeWatchedDir(page.controller.defaultScreenshotsDir)
                    } else {
                        page.controller.addWatchedDir(page.controller.defaultScreenshotsDir)
                    }
                }
            }

            TextSwitch {
                text: qsTr("Downloads")
                description: page.controller ? page.controller.defaultDownloadsDir : ""
                automaticCheck: false
                checked: page.controller ? page.isWatched(page.controller.defaultDownloadsDir, page.controller.watchedDirs) : false
                onClicked: {
                    if (!page.controller) {
                        return
                    }
                    if (checked) {
                        page.controller.removeWatchedDir(page.controller.defaultDownloadsDir)
                    } else {
                        page.controller.addWatchedDir(page.controller.defaultDownloadsDir)
                    }
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: page.controller && page.controller.errorMessage.length > 0
                color: Theme.errorColor
                font.pixelSize: Theme.fontSizeSmall
                wrapMode: Text.Wrap
                text: page.controller ? page.controller.errorMessage : ""
            }

            SectionHeader {
                text: qsTr("Watched folders")
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: !page.controller || page.controller.watchedDirs.length === 0
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                wrapMode: Text.Wrap
                text: qsTr("No folders selected. Add a folder below or enable Camera above.")
            }

            Repeater {
                model: page.controller ? page.controller.watchedDirs : []

                delegate: ListItem {
                    width: column.width
                    contentHeight: Theme.itemSizeSmall

                    Label {
                        anchors {
                            left: parent.left
                            leftMargin: Theme.horizontalPageMargin
                            right: removeBtn.left
                            rightMargin: Theme.paddingSmall
                            verticalCenter: parent.verticalCenter
                        }
                        text: modelData
                        color: Theme.primaryColor
                        font.pixelSize: Theme.fontSizeSmall
                        truncationMode: TruncationMode.Fade
                    }

                    IconButton {
                        id: removeBtn
                        anchors {
                            right: parent.right
                            rightMargin: Theme.paddingSmall
                            verticalCenter: parent.verticalCenter
                        }
                        icon.source: "image://theme/icon-m-clear"
                        onClicked: {
                            if (page.controller) {
                                page.controller.removeWatchedDir(modelData)
                            }
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: Theme.paddingSmall
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Add folder")
                onClicked: page.openFolderPicker()
            }
        }

        VerticalScrollDecorator {}
    }
}
