import QtQuick 2.6
import Sailfish.Silica 1.0

Page {
    id: page
    allowedOrientations: Orientation.All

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

    SilicaListView {
        id: listView
        anchors.fill: parent
        model: systemdManager.serviceModel

        PullDownMenu {
            MenuItem {
                text: qsTr("Refresh")
                onClicked: systemdManager.refresh()
            }
        }

        header: PageHeader {
            title: qsTr("Configuration")
        }

        ViewPlaceholder {
            enabled: listView.count === 0 && !systemdManager.busy
            text: qsTr("No SailToys services found")
            hintText: qsTr("Install a SailToys module such as harbour-sailtoys-snapshare to configure it here.")
        }

        delegate: ListItem {
            id: listItem
            contentHeight: Theme.itemSizeMedium
            onClicked: {
                pageStack.push(Qt.resolvedUrl("UnitDetailPage.qml"), {
                    unitName: model.unitName,
                    displayName: model.displayName,
                    iconSource: model.iconSource,
                    uiPage: model.uiPage,
                    isToy: model.isToy
                })
            }

            Image {
                id: iconImg
                anchors {
                    left: parent.left
                    leftMargin: Theme.horizontalPageMargin
                    verticalCenter: parent.verticalCenter
                }
                width: Theme.iconSizeMedium
                height: Theme.iconSizeMedium
                source: model.iconSource
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }

            Column {
                anchors {
                    left: iconImg.right
                    leftMargin: Theme.paddingMedium
                    right: rightStatusRow.left
                    rightMargin: Theme.paddingSmall
                    verticalCenter: parent.verticalCenter
                }

                Label {
                    width: parent.width
                    text: model.displayName
                    color: listItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                    truncationMode: TruncationMode.Fade
                }

                Label {
                    width: parent.width
                    text: model.unitName
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: listItem.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                    truncationMode: TruncationMode.Fade
                }
            }

            Row {
                id: rightStatusRow
                anchors {
                    right: parent.right
                    rightMargin: Theme.horizontalPageMargin
                    verticalCenter: parent.verticalCenter
                }
                spacing: Theme.paddingSmall

                Rectangle {
                    visible: model.unitFileState === "enabled"
                    anchors.verticalCenter: parent.verticalCenter
                    width: autoCfgLabel.implicitWidth + Theme.paddingSmall * 1.2
                    height: autoCfgLabel.implicitHeight + Theme.paddingSmall * 0.4
                    radius: height / 2
                    color: Theme.rgba(Theme.highlightColor, 0.20)
                    border.color: Theme.rgba(Theme.highlightColor, 0.55)
                    border.width: Theme.pixelRatio

                    Label {
                        id: autoCfgLabel
                        anchors.centerIn: parent
                        text: qsTr("Auto")
                        font.pixelSize: Theme.fontSizeTiny
                        color: Theme.highlightColor
                    }
                }

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.paddingSmall * 1.1
                    height: Theme.paddingSmall * 1.1
                    radius: width / 2
                    color: page.stateColor(model.activeState)
                }

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: model.activeState
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryColor
                }

                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://theme/icon-m-right"
                    opacity: 0.65
                }
            }
        }

        VerticalScrollDecorator { }
    }
}
