import QtQuick 2.6
import Sailfish.Silica 1.0
import Sailfish.Share 1.0

Item {
    id: root

    property bool expanded: false
    property bool confirmDismissAllVisible: false
    property real edgeMargin: Theme.paddingMedium
    property real buttonSize: Math.round(Theme.itemSizeMedium)
    property real polaroidW: Math.round(buttonSize * 0.68)
    property real polaroidH: Math.round(buttonSize * 0.80)
    property real tiltStepDeg: 3.0
    property real panelWidth: Math.min(width - 2 * edgeMargin, Math.round(width * 0.78))
    property real panelHeight: Math.round(Theme.itemSizeHuge * 1.55)
    property real dialogWidth: Math.min(width - 2 * edgeMargin, Math.round(width * 0.76))

    readonly property bool activeVisible: overlayController.overlayVisible && overlayController.stagedCount > 0

    function syncMask() {
        if (!activeVisible || mainButtonMouseArea.drag.active) {
            return
        }
        maskSyncTimer.restart()
    }

    function syncMaskNow() {
        applyMaskNow()
    }

    function applyMaskNow() {
        if (mainButtonMouseArea.drag.active || !activeVisible) {
            return
        }
        var bx = Math.round(mainButton.x)
        var by = Math.round(mainButton.y)
        var bw = Math.round(mainButton.width)
        var bh = Math.round(mainButton.height)

        var px = 0
        var py = 0
        var pw = 0
        var ph = 0
        if (confirmDismissAllVisible && confirmDialogLoader.item) {
            px = Math.round(confirmDialogLoader.item.x)
            py = Math.round(confirmDialogLoader.item.y)
            pw = Math.round(confirmDialogLoader.item.width)
            ph = Math.round(confirmDialogLoader.item.height)
        } else if (expanded && carouselLoader.item) {
            px = Math.round(carouselLoader.item.x)
            py = Math.round(carouselLoader.item.y)
            pw = Math.round(carouselLoader.item.width)
            ph = Math.round(carouselLoader.item.height)
        }
        overlayController.setInteractiveRects(bx, by, bw, bh, px, py, pw, ph)
    }

    function resetUiState() {
        confirmDismissAllVisible = false
        expanded = false
    }

    function triggerSharePhoto(path, mime) {
        if (!path) {
            return
        }
        shareAction.resources = [ path ]
        shareAction.mimeType = mime || "image/*"
        overlayController.notifyShareTriggered(path)
        shareAction.trigger()
    }

    function clampButtonPosition() {
        if (width <= 0 || height <= 0) {
            return
        }
        var maxX = Math.max(edgeMargin, width - buttonSize - edgeMargin)
        var maxY = Math.max(edgeMargin * 2, height - buttonSize - edgeMargin * 2)
        if (overlayController.buttonX >= 0 && overlayController.buttonY >= 0) {
            mainButton.x = Math.min(Math.max(edgeMargin, overlayController.buttonX), maxX)
            mainButton.y = Math.min(Math.max(edgeMargin * 2, overlayController.buttonY), maxY)
        } else {
            mainButton.x = maxX
            mainButton.y = Math.min(Math.max(edgeMargin * 2, Math.round(height * 0.25)), maxY)
        }
    }

    Component.onCompleted: {
        clampButtonPosition()
        syncMask()
    }

    onWidthChanged: {
        clampButtonPosition()
        syncMask()
    }
    onHeightChanged: {
        clampButtonPosition()
        syncMask()
    }
    onExpandedChanged: syncMask()
    onConfirmDismissAllVisibleChanged: syncMask()
    onActiveVisibleChanged: {
        if (!activeVisible) {
            maskSyncTimer.stop()
            confirmDismissAllVisible = false
            expanded = false
        } else {
            clampButtonPosition()
            syncMask()
        }
    }

    Timer {
        id: maskSyncTimer
        interval: 35
        repeat: false
        onTriggered: root.applyMaskNow()
    }

    ShareAction {
        id: shareAction
        title: qsTr("Share image")
    }

    // Floating movable Polaroid stack button
    Item {
        id: mainButton
        objectName: "floatingProxyButton"
        visible: root.activeVisible
        width: root.buttonSize
        height: root.buttonSize
        scale: mainButtonMouseArea.pressed ? 0.94 : 1.0

        onXChanged: root.syncMask()
        onYChanged: root.syncMask()

        // Extra border fragment below the 3rd card when > 3 images are staged
        Rectangle {
            visible: overlayController.stagedCount > 3
            width: root.polaroidW
            height: root.polaroidH
            x: Math.round((parent.width - width) / 2) + Math.round(Theme.dp(4))
            y: Math.round((parent.height - height) / 2) + Math.round(Theme.dp(2))
            rotation: root.tiltStepDeg * 3
            antialiasing: true
            radius: Math.max(2, Math.round(Theme.dp(2)))
            color: "#ebebeb"
            border.width: 1
            border.color: "#70000000"
        }

        // Back card (index 2 when >= 3 images, tilted 2 * R = 6 deg)
        Rectangle {
            visible: overlayController.stagedCount >= 3
            width: root.polaroidW
            height: root.polaroidH
            x: Math.round((parent.width - width) / 2) + Math.round(Theme.dp(2))
            y: Math.round((parent.height - height) / 2) + Math.round(Theme.dp(1))
            rotation: root.tiltStepDeg * 2
            antialiasing: true
            radius: Math.max(2, Math.round(Theme.dp(2)))
            color: "#f7f7f7"
            border.width: 1
            border.color: "#70000000"

            Image {
                anchors {
                    fill: parent
                    topMargin: Math.max(3, Math.round(parent.width * 0.07))
                    leftMargin: Math.max(3, Math.round(parent.width * 0.07))
                    rightMargin: Math.max(3, Math.round(parent.width * 0.07))
                    bottomMargin: Math.max(8, Math.round(parent.height * 0.21))
                }
                source: (root.activeVisible && overlayController.stagedCount >= 3)
                        ? ("file://" + overlayController.stagedFilePath(2))
                        : ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true
                smooth: true
                antialiasing: true
                sourceSize.width: 144
                sourceSize.height: 144
            }
        }

        // Middle card (index 1 when >= 2 images, tilted R = 3 deg)
        Rectangle {
            visible: overlayController.stagedCount >= 2
            width: root.polaroidW
            height: root.polaroidH
            x: Math.round((parent.width - width) / 2) + Math.round(Theme.dp(1))
            y: Math.round((parent.height - height) / 2)
            rotation: root.tiltStepDeg
            antialiasing: true
            radius: Math.max(2, Math.round(Theme.dp(2)))
            color: "#fafafa"
            border.width: 1
            border.color: "#70000000"

            Image {
                anchors {
                    fill: parent
                    topMargin: Math.max(3, Math.round(parent.width * 0.07))
                    leftMargin: Math.max(3, Math.round(parent.width * 0.07))
                    rightMargin: Math.max(3, Math.round(parent.width * 0.07))
                    bottomMargin: Math.max(8, Math.round(parent.height * 0.21))
                }
                source: (root.activeVisible && overlayController.stagedCount >= 2)
                        ? ("file://" + overlayController.stagedFilePath(1))
                        : ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: true
                smooth: true
                antialiasing: true
                sourceSize.width: 144
                sourceSize.height: 144
            }
        }

        // Front Polaroid card (index 0, drawn straight)
        Rectangle {
            visible: overlayController.stagedCount >= 1
            width: root.polaroidW
            height: root.polaroidH
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)
            rotation: 0
            antialiasing: true
            radius: Math.max(2, Math.round(Theme.dp(2)))
            color: "#ffffff"
            border.width: root.expanded ? Math.max(2, Math.round(Theme.dp(2))) : 1
            border.color: root.expanded ? "#5ee0d4" : "#80000000"

            Rectangle {
                anchors {
                    fill: parent
                    topMargin: Math.max(3, Math.round(parent.width * 0.07))
                    leftMargin: Math.max(3, Math.round(parent.width * 0.07))
                    rightMargin: Math.max(3, Math.round(parent.width * 0.07))
                    bottomMargin: Math.max(8, Math.round(parent.height * 0.21))
                }
                color: "#1a2834"
                clip: true

                Image {
                    anchors.fill: parent
                    source: (root.activeVisible && overlayController.stagedCount >= 1)
                            ? ("file://" + overlayController.stagedFilePath(0))
                            : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    smooth: true
                    sourceSize.width: 144
                    sourceSize.height: 144
                }
            }
        }

        // Staged count badge
        Rectangle {
            visible: overlayController.stagedCount > 0
            anchors {
                top: parent.top
                right: parent.right
            }
            width: Math.max(badgeLabel.implicitWidth + Theme.paddingSmall, Theme.fontSizeSmall * 1.4)
            height: Theme.fontSizeSmall * 1.4
            radius: height / 2
            color: "#0e7694"
            border.width: 1
            border.color: "#cc5ee0d4"

            Label {
                id: badgeLabel
                anchors.centerIn: parent
                text: String(overlayController.stagedCount)
                font.pixelSize: Theme.fontSizeTiny
                font.bold: true
                color: "white"
            }
        }

        MouseArea {
            id: mainButtonMouseArea
            objectName: "floatingProxyButtonArea"
            anchors.fill: parent
            drag.target: mainButton
            drag.axis: Drag.XAndYAxis
            drag.minimumX: root.edgeMargin
            drag.maximumX: Math.max(root.edgeMargin, root.width - mainButton.width - root.edgeMargin)
            drag.minimumY: root.edgeMargin * 2
            drag.maximumY: Math.max(root.edgeMargin * 2, root.height - mainButton.height - root.edgeMargin * 2)
            drag.threshold: Theme.startDragDistance

            property real pressX: 0
            property real pressY: 0
            property bool longPressed: false

            onPressed: {
                pressX = mainButton.x
                pressY = mainButton.y
                longPressed = false
            }

            onReleased: {
                if (drag.active || Math.abs(mainButton.x - pressX) + Math.abs(mainButton.y - pressY) >= Theme.startDragDistance) {
                    overlayController.saveButtonPosition(Math.round(mainButton.x), Math.round(mainButton.y))
                    root.syncMask()
                }
            }

            onClicked: {
                if (longPressed) {
                    return
                }
                var moved = Math.abs(mainButton.x - pressX) + Math.abs(mainButton.y - pressY)
                if (moved < Theme.startDragDistance) {
                    if (root.confirmDismissAllVisible) {
                        root.confirmDismissAllVisible = false
                    } else {
                        root.expanded = !root.expanded
                    }
                }
            }

            onPressAndHold: {
                var moved = Math.abs(mainButton.x - pressX) + Math.abs(mainButton.y - pressY)
                if (moved < Theme.startDragDistance && root.expanded) {
                    longPressed = true
                    root.confirmDismissAllVisible = true
                }
            }
        }

        Connections {
            target: mainButtonMouseArea.drag
            onActiveChanged: {
                if (!mainButtonMouseArea.drag.active) {
                    overlayController.saveButtonPosition(Math.round(mainButton.x), Math.round(mainButton.y))
                    root.syncMask()
                }
            }
        }
    }

    // Lazily instantiated expanded image carousel panel
    Loader {
        id: carouselLoader
        active: root.activeVisible && root.expanded && !root.confirmDismissAllVisible
        onLoaded: root.syncMask()
        onActiveChanged: root.syncMask()

        sourceComponent: Rectangle {
            id: carouselPanel
            objectName: "floatingCarouselPanel"
            width: root.panelWidth
            height: root.panelHeight
            x: Math.min(Math.max(root.edgeMargin, mainButton.x + mainButton.width - width),
                        Math.max(root.edgeMargin, root.width - width - root.edgeMargin))
            y: {
                var belowY = mainButton.y + mainButton.height + root.edgeMargin
                if (belowY + height <= root.height - root.edgeMargin) {
                    return belowY
                }
                return Math.max(root.edgeMargin * 2, mainButton.y - height - root.edgeMargin)
            }
            radius: Theme.paddingMedium
            color: "#f0101820"
            border.width: Math.max(2, Math.round(Theme.dp(2)))
            border.color: "#cc5ee0d4"
            clip: true

            onXChanged: root.syncMask()
            onYChanged: root.syncMask()
            onWidthChanged: root.syncMask()
            onHeightChanged: root.syncMask()

            Column {
                anchors {
                    fill: parent
                    margins: Theme.paddingSmall
                }
                spacing: Theme.paddingSmall / 2

                Row {
                    width: parent.width
                    spacing: Theme.paddingSmall

                    Label {
                        text: qsTr("Images (%1)").arg(overlayController.stagedCount)
                        font.pixelSize: Theme.fontSizeExtraSmall
                        font.bold: true
                        color: Theme.highlightColor
                    }

                    Label {
                        width: parent.width - x
                        horizontalAlignment: Text.AlignRight
                        text: qsTr("Hold image to share")
                        font.pixelSize: Theme.fontSizeTiny
                        color: Theme.secondaryColor
                        elide: Text.ElideRight
                    }
                }

                ListView {
                    id: carouselView
                    objectName: "imageCarouselList"
                    width: parent.width
                    height: parent.height - Theme.fontSizeExtraSmall - Theme.paddingMedium * 1.4
                    orientation: ListView.Horizontal
                    snapMode: ListView.SnapOneItem
                    highlightRangeMode: ListView.StrictlyEnforceRange
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    cacheBuffer: 1
                    model: overlayController.stagedImages

                    delegate: Item {
                        width: carouselView.width
                        height: carouselView.height

                        Rectangle {
                            anchors {
                                fill: parent
                                margins: Theme.paddingSmall / 2
                            }
                            radius: Math.max(3, Math.round(Theme.dp(3)))
                            color: cardArea.pressed ? "#eaeaea" : "#ffffff"
                            border.width: 1
                            border.color: "#60000000"
                            clip: true

                            Rectangle {
                                id: photoFrame
                                anchors {
                                    top: parent.top
                                    left: parent.left
                                    right: parent.right
                                    bottom: fileLabel.top
                                    topMargin: Theme.paddingSmall * 0.7
                                    leftMargin: Theme.paddingSmall * 0.7
                                    rightMargin: Theme.paddingSmall * 0.7
                                    bottomMargin: Theme.paddingSmall * 0.35
                                }
                                color: "#15202b"
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    source: modelData.filePath ? ("file://" + modelData.filePath) : ""
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: true
                                    sourceSize.width: 360
                                    sourceSize.height: 360
                                }
                            }

                            MouseArea {
                                id: cardArea
                                objectName: "carouselImageArea"
                                anchors.fill: parent
                                onPressAndHold: {
                                    root.triggerSharePhoto(modelData.filePath, modelData.mimeType)
                                }
                            }

                            // Overlaid dismiss button (does not delete file on disk)
                            Rectangle {
                                id: itemDismissButton
                                objectName: "carouselDismissButton"
                                anchors {
                                    top: photoFrame.top
                                    right: photoFrame.right
                                    margins: Theme.paddingSmall / 2
                                }
                                width: dismissLabel.implicitWidth + Theme.paddingMedium
                                height: Theme.iconSizeSmallPlus
                                radius: height / 2
                                color: itemDismissArea.pressed ? "#e6d9534f" : "#cc000000"
                                border.width: 1
                                border.color: "#80ffffff"

                                Label {
                                    id: dismissLabel
                                    anchors.centerIn: parent
                                    text: qsTr("Dismiss")
                                    font.pixelSize: Theme.fontSizeTiny
                                    font.bold: true
                                    color: "white"
                                }

                                MouseArea {
                                    id: itemDismissArea
                                    anchors.fill: parent
                                    onClicked: overlayController.dismissImage(modelData.filePath)
                                }
                            }

                            Label {
                                id: fileLabel
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                    bottom: parent.bottom
                                    leftMargin: Theme.paddingSmall
                                    rightMargin: Theme.paddingSmall
                                    bottomMargin: Theme.paddingSmall * 0.45
                                }
                                text: modelData.fileName
                                font.pixelSize: Theme.fontSizeTiny
                                color: "#222222"
                                elide: Text.ElideMiddle
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }
                    }
                }

                // Carousel indicator dots
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: Theme.paddingSmall / 2
                    visible: carouselView.count > 1

                    Repeater {
                        model: carouselView.count
                        Rectangle {
                            width: Theme.paddingSmall * 0.8
                            height: Theme.paddingSmall * 0.8
                            radius: width / 2
                            color: index === carouselView.currentIndex ? "#5ee0d4" : "#55ffffff"
                        }
                    }
                }
            }
        }
    }

    // Lazily instantiated confirmation dialog for "dismiss all"
    Loader {
        id: confirmDialogLoader
        active: root.activeVisible && root.confirmDismissAllVisible
        onLoaded: root.syncMask()
        onActiveChanged: root.syncMask()

        sourceComponent: Rectangle {
            id: confirmDialog
            objectName: "dismissAllConfirmDialog"
            width: root.dialogWidth
            height: confirmCol.height + Theme.paddingLarge * 1.4
            x: Math.round((root.width - width) / 2)
            y: {
                var belowY = mainButton.y + mainButton.height + root.edgeMargin
                if (belowY + height <= root.height - root.edgeMargin) {
                    return belowY
                }
                return Math.max(root.edgeMargin * 2, mainButton.y - height - root.edgeMargin)
            }
            radius: Theme.paddingMedium
            color: "#f5101820"
            border.width: Math.max(2, Math.round(Theme.dp(2)))
            border.color: "#f44336"

            onXChanged: root.syncMask()
            onYChanged: root.syncMask()
            onWidthChanged: root.syncMask()
            onHeightChanged: root.syncMask()

            Column {
                id: confirmCol
                anchors {
                    centerIn: parent
                    margins: Theme.paddingMedium
                }
                width: parent.width - Theme.paddingLarge * 2
                spacing: Theme.paddingMedium

                Label {
                    width: parent.width
                    text: qsTr("Dismiss all images?")
                    font.pixelSize: Theme.fontSizeMedium
                    font.bold: true
                    color: Theme.primaryColor
                    horizontalAlignment: Text.AlignHCenter
                }

                Label {
                    width: parent.width
                    text: overlayController.stagedCount === 1
                          ? qsTr("Remove this image from SnapShare? The file on disk will not be deleted.")
                          : qsTr("Remove %1 images from SnapShare? Files on disk will not be deleted.")
                                .arg(overlayController.stagedCount)
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryColor
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                }

                Row {
                    width: parent.width
                    spacing: Theme.paddingMedium

                    Button {
                        objectName: "cancelDismissAllButton"
                        width: (parent.width - parent.spacing) / 2
                        text: qsTr("Cancel")
                        onClicked: root.confirmDismissAllVisible = false
                    }

                    Button {
                        objectName: "confirmDismissAllButton"
                        width: (parent.width - parent.spacing) / 2
                        text: qsTr("Dismiss all")
                        onClicked: {
                            root.confirmDismissAllVisible = false
                            root.expanded = false
                            overlayController.dismissAll()
                        }
                    }
                }
            }
        }
    }
}
