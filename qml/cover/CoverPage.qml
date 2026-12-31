import QtQuick 2.6
import Sailfish.Silica 1.0

CoverBackground {
    id: cover

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.rgba(Theme.highlightDimmerColor, 0.35) }
            GradientStop { position: 1.0; color: Theme.rgba(Theme.highlightDimmerColor, 0.85) }
        }
    }

    Item {
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            topMargin: Theme.paddingLarge
            leftMargin: Theme.paddingMedium
            rightMargin: Theme.paddingMedium
            bottomMargin: Theme.itemSizeLarge + Theme.paddingMedium
        }

        Column {
            anchors.centerIn: parent
            width: parent.width
            spacing: Theme.paddingSmall

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Theme.iconSizeLarge
                height: Theme.iconSizeLarge
                source: "image://theme/icon-m-developer-mode"
                fillMode: Image.PreserveAspectFit
            }

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("SailToys")
                color: Theme.primaryColor
                font.pixelSize: Theme.fontSizeMedium
                truncationMode: TruncationMode.Fade
            }

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("%1 / %2 running")
                      .arg(systemdManager.serviceModel.runningToyCount)
                      .arg(systemdManager.serviceModel.toyCount)
                color: Theme.highlightColor
                font.pixelSize: Theme.fontSizeSmall
                wrapMode: Text.Wrap
            }

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("%1 errors")
                      .arg(systemdManager.serviceModel.errorToyCount)
                color: systemdManager.serviceModel.errorToyCount > 0
                       ? "#f44336"
                       : Theme.secondaryColor
                font.pixelSize: Theme.fontSizeExtraSmall
                wrapMode: Text.Wrap
            }
        }
    }

    CoverActionList {
        CoverAction {
            iconSource: "image://theme/icon-cover-refresh"
            onTriggered: systemdManager.refresh()
        }
    }
}
