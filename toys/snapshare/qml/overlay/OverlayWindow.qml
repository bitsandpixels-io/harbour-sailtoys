import QtQuick 2.6
import Sailfish.Silica 1.0
import Sailfish.Share 1.0

Item {
    id: root

    property string photoPath: ""
    property string photoMimeType: "image/jpeg"
    property bool cardVisible: false
    property real cardWidth: Math.round(Math.min(width * 0.44, Theme.itemSizeHuge * 2.1))
    property real cardHeight: Math.round(cardWidth * 0.92)
    property real edgeMargin: Theme.paddingLarge

    function baseName(path) {
        if (!path) {
            return ""
        }
        var parts = path.split("/")
        return parts[parts.length - 1]
    }

    function syncMask() {
        if (cardMouseArea.drag.active) {
            return
        }
        maskSyncTimer.restart()
    }

    function applyMaskNow() {
        if (cardMouseArea.drag.active || !cardVisible || !card.visible) {
            return
        }
        overlayController.setInteractiveRect(
            Math.round(card.x),
            Math.round(card.y),
            Math.round(card.width),
            Math.round(card.height)
        )
    }

    function presentPhoto(path, mime) {
        photoPath = path
        photoMimeType = mime || "image/*"

        if (!cardVisible) {
            card.x = Math.max(edgeMargin, root.width - card.width - edgeMargin)
            card.y = Math.max(edgeMargin * 3, Math.round(root.height * 0.22))
        }
        cardVisible = true
        autoHideTimer.restart()
        applyMaskNow()
    }

    function dismissOverlay() {
        autoHideTimer.stop()
        cardVisible = false
        photoPath = ""
        maskSyncTimer.stop()
        overlayController.notifyOverlayDismissed()
    }

    function triggerShareNow() {
        if (!photoPath) {
            return
        }
        autoHideTimer.stop()
        shareAction.resources = [ photoPath ]
        shareAction.mimeType = photoMimeType
        overlayController.notifyShareTriggered(photoPath)
        shareAction.trigger()
    }

    function triggerSharePhoto(path, mime) {
        if (path) {
            photoPath = path
        }
        if (mime) {
            photoMimeType = mime
        }
        triggerShareNow()
    }

    onWidthChanged: {
        if (cardVisible) {
            card.x = Math.min(Math.max(edgeMargin, card.x), Math.max(edgeMargin, root.width - card.width - edgeMargin))
            syncMask()
        }
    }
    onHeightChanged: {
        if (cardVisible) {
            card.y = Math.min(Math.max(edgeMargin, card.y), Math.max(edgeMargin, root.height - card.height - edgeMargin))
            syncMask()
        }
    }

    Timer {
        id: autoHideTimer
        interval: 25000
        repeat: false
        onTriggered: dismissOverlay()
    }

    Timer {
        id: maskSyncTimer
        interval: 16
        repeat: false
        onTriggered: root.applyMaskNow()
    }

    ShareAction {
        id: shareAction
        title: qsTr("Share photo")
        onDone: dismissOverlay()
    }

    Rectangle {
        id: card
        objectName: "floatingShareCard"
        visible: root.cardVisible && root.photoPath.length > 0
        width: root.cardWidth
        height: root.cardHeight
        x: Math.max(root.edgeMargin, root.width - width - root.edgeMargin)
        y: Math.max(root.edgeMargin * 3, Math.round(root.height * 0.22))
        radius: Theme.paddingMedium
        clip: true
        color: "#ea101820"
        border.width: Math.max(2, Math.round(Theme.dp(2)))
        border.color: cardMouseArea.pressed ? "#5ee0d4" : "#cc5ee0d4"

        onXChanged: root.syncMask()
        onYChanged: root.syncMask()
        onWidthChanged: root.syncMask()
        onHeightChanged: root.syncMask()
        onVisibleChanged: root.syncMask()

        MouseArea {
            id: cardMouseArea
            objectName: "floatingShareTapArea"
            anchors.fill: parent
            drag.target: card
            drag.axis: Drag.XAndYAxis
            drag.minimumX: root.edgeMargin
            drag.maximumX: Math.max(root.edgeMargin, root.width - card.width - root.edgeMargin)
            drag.minimumY: root.edgeMargin
            drag.maximumY: Math.max(root.edgeMargin, root.height - card.height - root.edgeMargin)
            drag.threshold: Theme.startDragDistance

            property real pressX: 0
            property real pressY: 0

            onPressed: {
                pressX = card.x
                pressY = card.y
                autoHideTimer.restart()
            }

            onReleased: {
                if (!drag.active) {
                    root.syncMask()
                }
            }

            onClicked: {
                var moved = Math.abs(card.x - pressX) + Math.abs(card.y - pressY)
                if (moved < Theme.startDragDistance) {
                    root.triggerShareNow()
                }
            }
        }

        Connections {
            target: cardMouseArea.drag
            onActiveChanged: {
                if (!cardMouseArea.drag.active) {
                    root.syncMask()
                }
            }
        }

        Column {
            anchors {
                fill: parent
                margins: Theme.paddingSmall
            }
            spacing: Theme.paddingSmall / 2

            Item {
                width: parent.width
                height: parent.height - captionLabel.height - parent.spacing

                Image {
                    id: previewImage
                    anchors.fill: parent
                    source: root.photoPath ? ("file://" + root.photoPath) : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: false
                    smooth: true
                    sourceSize.width: 320
                    sourceSize.height: 320
                }

                Rectangle {
                    anchors {
                        left: parent.left
                        bottom: parent.bottom
                        margins: Theme.paddingSmall / 2
                    }
                    width: shareBadgeLabel.width + Theme.paddingMedium
                    height: shareBadgeLabel.height + Theme.paddingSmall / 2
                    radius: height / 2
                    color: "#cc0e7694"

                    Label {
                        id: shareBadgeLabel
                        anchors.centerIn: parent
                        text: qsTr("Share")
                        font.pixelSize: Theme.fontSizeTiny
                        font.bold: true
                        color: "white"
                    }
                }

                Rectangle {
                    id: closeButton
                    objectName: "floatingCloseButton"
                    anchors {
                        top: parent.top
                        right: parent.right
                        margins: Theme.paddingSmall / 3
                    }
                    width: Theme.iconSizeSmallPlus
                    height: Theme.iconSizeSmallPlus
                    radius: width / 2
                    color: closeArea.pressed ? "#e6d9534f" : "#c0000000"
                    border.width: 1
                    border.color: "#80ffffff"

                    Label {
                        anchors.centerIn: parent
                        text: "×"
                        font.pixelSize: Theme.fontSizeSmall
                        font.bold: true
                        color: "white"
                    }

                    MouseArea {
                        id: closeArea
                        anchors.fill: parent
                        onClicked: root.dismissOverlay()
                    }
                }
            }

            Label {
                id: captionLabel
                width: parent.width
                text: root.baseName(root.photoPath)
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.primaryColor
                elide: Text.ElideMiddle
                maximumLineCount: 1
                clip: true
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }
}
