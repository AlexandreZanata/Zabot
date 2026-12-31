import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt.labs.folderlistmodel
import Zabot

// The files of the session's folder, with a preview.
Item {
    id: root
    property string folder
    readonly property url home: folder === "" ? "" : "file://" + folder.split("/").map(encodeURIComponent).join("/")
    property url selected: ""
    onHomeChanged: {
        selected = ""
        list.folder = home
    }

    FolderListModel {
        id: list
        showDirsFirst: true
        showDotAndDotDot: false
        showHidden: false
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: String(root.selected) === "" && root.folder !== ""
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            Layout.preferredHeight: 40
            Layout.fillHeight: false
            IconButton {
                iconName: "back"
                tip: qsTr("Pasta de cima")
                enabled: String(list.folder) !== String(root.home)
                onClicked: list.folder = list.parentFolder
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: {
                    const here = Dev.localPath(list.folder)
                    return here.length > root.folder.length ? here.slice(root.folder.length + 1) : root.folder.split("/").pop()
                }
                color: Theme.secondary
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideLeft
            }
            IconButton {
                iconName: "external"
                tip: qsTr("Abrir a pasta")
                onClicked: Actions.openFolder(Dev.localPath(list.folder))
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.visible && root.folder !== "" ? list : null
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: row
                required property string fileName
                required property url fileUrl
                required property bool fileIsDir
                width: ListView.view.width
                implicitHeight: 32
                hoverEnabled: true
                Accessible.name: fileName
                onClicked: fileIsDir ? list.folder = fileUrl : root.selected = fileUrl
                background: Rectangle {
                    color: row.hovered ? Theme.hover : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 8
                    Icon {
                        Layout.leftMargin: 14
                        name: row.fileIsDir ? "folder" : "file"
                        size: 15
                        color: Theme.muted
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: row.fileName
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideMiddle
                    }
                }
            }
        }
    }
    Loader {
        anchors.fill: parent
        active: String(root.selected) !== ""
        sourceComponent: FilePreview {
            file: root.selected
            home: root.home
            onClosed: root.selected = ""
        }
    }
    Text {
        anchors.centerIn: parent
        width: parent.width - 40
        visible: root.folder === ""
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("A pasta aparece aqui depois da primeira mensagem.")
        color: Theme.muted
        font.pixelSize: Theme.fontSmall
    }
}
