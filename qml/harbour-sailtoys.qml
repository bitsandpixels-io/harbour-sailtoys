import QtQuick 2.6
import Sailfish.Silica 1.0
import harbour.sailtoys 1.0
import "pages"

ApplicationWindow {
    id: appWindow

    initialPage: Component {
        MainPage { }
    }
    cover: Qt.resolvedUrl("cover/CoverPage.qml")
    allowedOrientations: defaultAllowedOrientations

    function openToyPage(uiPageUrl) {
        if (!uiPageUrl || uiPageUrl.length === 0) {
            return
        }
        pageStack.push(uiPageUrl)
    }

    Binding {
        target: systemdManager
        property: "appActive"
        value: Qt.application.active
    }

    Connections {
        target: Qt.application
        onActiveChanged: {
            if (!Qt.application.active) {
                hideTimer.stop()
                notificationBanner.shown = false
            }
        }
    }

    Connections {
        target: systemdManager
        onServiceActionCompleted: {
            if (Qt.application.active) {
                notificationBanner.show(message, !success)
            }
        }
    }

    Rectangle {
        id: notificationBanner

        property string text: ""
        property bool isError: false
        property bool shown: false

        function show(message, errorFlag) {
            if (!Qt.application.active || !message || message.length === 0) {
                return
            }
            text = message
            isError = !!errorFlag
            shown = true
            hideTimer.restart()
        }

        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            margins: Theme.paddingMedium
        }
        z: 100
        height: notifLabel.height + Theme.paddingMedium * 2
        radius: Theme.paddingSmall
        color: Theme.rgba(Theme.highlightDimmerColor, 0.96)
        border.color: isError
                      ? Theme.rgba("#f44336", 0.75)
                      : Theme.rgba(Theme.highlightColor, 0.5)
        border.width: Theme.pixelRatio
        opacity: shown ? 1.0 : 0.0
        visible: opacity > 0.01

        Behavior on opacity {
            FadeAnimator { duration: 200 }
        }

        Timer {
            id: hideTimer
            interval: 3000
            onTriggered: notificationBanner.shown = false
        }

        MouseArea {
            anchors.fill: parent
            onClicked: {
                hideTimer.stop()
                notificationBanner.shown = false
            }
        }

        Label {
            id: notifLabel
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                margins: Theme.paddingMedium
            }
            text: notificationBanner.text
            color: Theme.primaryColor
            font.pixelSize: Theme.fontSizeSmall
            wrapMode: Text.Wrap
            maximumLineCount: 3
            truncationMode: TruncationMode.Fade
        }
    }
}
