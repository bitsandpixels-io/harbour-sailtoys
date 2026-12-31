import QtQuick 2.6
import Sailfish.Silica 1.0

Page {
    id: page
    objectName: "snapShareAboutPage"
    allowedOrientations: Orientation.All

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        Column {
            id: column
            width: page.width
            spacing: Theme.paddingMedium

            PageHeader {
                title: qsTr("About SnapShare")
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.primaryColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("SnapShare acts as a floating image clipboard. It collects photos from your watched folders and from Share menus in other apps so you can share them anywhere.")
            }

            SectionHeader {
                text: qsTr("How to use")
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("1. Start SnapShare and turn on automatic start if you want it ready after login.\n\n"
                           + "2. Open Configure from the pulley menu to choose which folders SnapShare watches, or send images to SnapShare from any app's Share menu.\n\n"
                           + "3. Drag the floating button anywhere on screen and tap it to expand the image carousel.\n\n"
                           + "4. Long-press an image in the carousel to share it, tap Dismiss to remove it from the tray, or long-press the main button while expanded to dismiss all.")
            }
        }

        VerticalScrollDecorator {}
    }
}
