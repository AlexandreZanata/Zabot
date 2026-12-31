import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// A dialog over the screen: heading, content and close.
Popup {
    id: root
    property string heading
    property string subtitle
    property int wide: 560
    default property alias content: slot.data

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(wide, parent ? parent.width - 48 : wide)
    height: Math.min(implicitHeight, parent ? parent.height - 48 : implicitHeight)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }
    contentItem: ColumnLayout {
        spacing: Theme.pad
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.heading
                    color: Theme.text
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: root.subtitle
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
            }
            IconButton {
                Layout.alignment: Qt.AlignTop
                iconName: "close"
                tip: qsTr("Fechar")
                onClicked: root.close()
            }
        }
        ColumnLayout {
            id: slot
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.pad
        }
    }
}
