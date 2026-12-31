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
                text: qsTr("SnapShare watches your chosen photo folders in the background and lets you share new pictures in one tap.")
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
                           + "2. Pick how new photos are shown under Mode: Floating Overlay, System Notification, or Both.\n\n"
                           + "3. Open Configure from the pulley menu to choose which folders SnapShare watches.\n\n"
                           + "4. Take a picture or tap Simulate Photo, then tap the pop-up or notification to share it.")
            }
        }

        VerticalScrollDecorator {}
    }
}
