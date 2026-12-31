import QtQuick 2.6
import Sailfish.Silica 1.0

Page {
    id: page
    allowedOrientations: Orientation.All

    property bool showSearch: false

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

    SilicaGridView {
        id: gridView
        anchors.fill: parent
        clip: true
        model: systemdManager.serviceModel
        cellWidth: width / (page.isLandscape ? 3 : 2)
        cellHeight: Math.round(cellWidth * 1.15)

        PullDownMenu {
            MenuItem {
                text: page.showSearch ? qsTr("Hide search") : qsTr("Search")
                onClicked: {
                    page.showSearch = !page.showSearch
                    if (!page.showSearch) {
                        systemdManager.serviceModel.searchQuery = ""
                    }
                }
            }
            MenuItem {
                objectName: "configurationMenuItem"
                text: qsTr("Configuration")
                enabled: systemdManager.serviceModel.toyCount > 0
                onClicked: pageStack.push(Qt.resolvedUrl("ConfigurationPage.qml"))
            }
            MenuItem {
                text: qsTr("Refresh")
                onClicked: systemdManager.refresh()
            }
        }

        ViewPlaceholder {
            enabled: gridView.count === 0 && !systemdManager.busy
            text: qsTr("No SailToys services found")
            hintText: qsTr("Install a SailToys module such as harbour-sailtoys-snapshare to manage it here.")
        }

        header: Column {
            id: headerColumn
            width: gridView.width
            spacing: Theme.paddingSmall

            PageHeader {
                title: qsTr("SailToys")
            }

            SearchField {
                id: searchField
                width: parent.width
                visible: page.showSearch
                placeholderText: qsTr("Search services...")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onTextChanged: systemdManager.serviceModel.searchQuery = text
                onVisibleChanged: {
                    if (visible) {
                        forceActiveFocus()
                    } else {
                        text = ""
                    }
                }
            }
        }

        delegate: Item {
            width: gridView.cellWidth
            height: gridView.cellHeight

            Rectangle {
                id: card
                anchors {
                    fill: parent
                    margins: Theme.paddingSmall / 2
                }
                radius: Theme.paddingSmall
                color: Theme.rgba(Theme.highlightBackgroundColor,
                                  tileBody.pressed ? 0.22 : (model.isToy ? 0.13 : 0.08))
                border.color: model.isToy
                              ? Theme.rgba(Theme.highlightColor, 0.45)
                              : Theme.rgba(Theme.primaryColor, 0.14)
                border.width: Theme.pixelRatio

                BackgroundItem {
                    id: tileBody
                    anchors {
                        top: parent.top
                        left: parent.left
                        right: parent.right
                        bottom: actionRow.top
                    }
                    onClicked: {
                        if (model.hasUi) {
                            appWindow.openToyPage(model.uiPage)
                        } else {
                            pageStack.push(Qt.resolvedUrl("UnitDetailPage.qml"), {
                                unitName: model.unitName,
                                displayName: model.displayName,
                                iconSource: model.iconSource,
                                uiPage: model.uiPage,
                                isToy: model.isToy
                            })
                        }
                    }

                    // Auto-start pill in top-left corner when enabled
                    Rectangle {
                        id: autoBadge
                        visible: model.unitFileState === "enabled"
                        anchors {
                            top: parent.top
                            left: parent.left
                            margins: Theme.paddingSmall
                        }
                        width: autoLabel.implicitWidth + Theme.paddingSmall * 1.4
                        height: autoLabel.implicitHeight + Theme.paddingSmall * 0.6
                        radius: height / 2
                        color: Theme.rgba(Theme.highlightColor, 0.22)
                        border.color: Theme.rgba(Theme.highlightColor, 0.6)
                        border.width: Theme.pixelRatio

                        Label {
                            id: autoLabel
                            anchors.centerIn: parent
                            text: qsTr("Auto")
                            font.pixelSize: Theme.fontSizeTiny
                            color: Theme.highlightColor
                        }
                    }

                    Column {
                        anchors {
                            verticalCenter: parent.verticalCenter
                            left: parent.left
                            right: parent.right
                            leftMargin: Theme.paddingSmall
                            rightMargin: Theme.paddingSmall
                        }
                        spacing: Theme.paddingSmall / 2

                        Item {
                            id: iconContainer
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Theme.iconSizeLarge + Theme.paddingMedium
                            height: Theme.iconSizeLarge

                            Image {
                                id: unitIcon
                                anchors.centerIn: parent
                                width: Theme.iconSizeLarge
                                height: Theme.iconSizeLarge
                                source: model.iconSource
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }

                            // Overlayed status badge in the icon corner
                            Rectangle {
                                id: statusBadge
                                anchors {
                                    top: parent.top
                                    right: parent.right
                                }
                                width: badgeRow.implicitWidth + Theme.paddingSmall * 1.2
                                height: badgeRow.implicitHeight + Theme.paddingSmall * 0.6
                                radius: height / 2
                                color: Theme.rgba("#11161c", 0.88)
                                border.color: page.stateColor(model.activeState)
                                border.width: Theme.pixelRatio * 1.5

                                Row {
                                    id: badgeRow
                                    anchors.centerIn: parent
                                    spacing: Theme.paddingSmall * 0.4

                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Theme.paddingSmall * 0.9
                                        height: Theme.paddingSmall * 0.9
                                        radius: width / 2
                                        color: page.stateColor(model.activeState)
                                    }

                                    Image {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: model.activeState === "active"
                                        width: Theme.fontSizeTiny
                                        height: Theme.fontSizeTiny
                                        source: "image://theme/icon-m-acknowledge"
                                        fillMode: Image.PreserveAspectFit
                                    }

                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: model.activeState
                                        font.pixelSize: Theme.fontSizeTiny
                                        color: Theme.primaryColor
                                    }
                                }
                            }
                        }

                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: model.displayName
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: model.isToy ? Theme.highlightColor : Theme.primaryColor
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }

                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: model.subState
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: Theme.secondaryColor
                            truncationMode: TruncationMode.Fade
                        }
                    }
                }

                // Thin divider above action buttons
                Rectangle {
                    anchors {
                        left: parent.left
                        right: parent.right
                        bottom: actionRow.top
                        leftMargin: Theme.paddingSmall
                        rightMargin: Theme.paddingSmall
                    }
                    height: Theme.pixelRatio
                    color: Theme.rgba(Theme.primaryColor, 0.10)
                }

                // Sibling button row outside tileBody so button taps never open UnitDetailPage
                Row {
                    id: actionRow
                    anchors {
                        bottom: parent.bottom
                        left: parent.left
                        right: parent.right
                    }
                    height: Theme.itemSizeExtraSmall

                    IconButton {
                        width: parent.width / 2
                        height: parent.height
                        icon.source: model.isActive
                                     ? "image://theme/icon-m-stop"
                                     : "image://theme/icon-m-play"
                        onClicked: {
                            if (model.isActive) {
                                systemdManager.stopService(model.unitName)
                            } else {
                                systemdManager.startService(model.unitName)
                            }
                        }
                    }

                    IconButton {
                        width: parent.width / 2
                        height: parent.height
                        icon.source: "image://theme/icon-m-refresh"
                        onClicked: systemdManager.restartService(model.unitName)
                    }
                }
            }
        }

        ViewPlaceholder {
            enabled: gridView.count === 0 && !systemdManager.busy
            text: qsTr("No matching user services")
            hintText: qsTr("Pull down to refresh or switch filter mode")
        }

        VerticalScrollDecorator { }
    }
}
