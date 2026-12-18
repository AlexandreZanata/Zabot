import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Tela de abertura reconstruída (o startup.qml original só existia no cache compilado do
// binário). Mostra a marca enquanto a janela principal carrega.
ApplicationWindow {
    id: root
    width: 380
    height: 200
    visible: true
    title: "zabot"
    color: Theme.frame
    flags: Qt.SplashScreen | Qt.FramelessWindowHint
    property bool updateAvailable: false
    property string detail: ""

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 12
        Avatar {
            Layout.alignment: Qt.AlignHCenter
            size: 56
            icon: "flabot"
            blinking: true
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: "zabot"
            color: Theme.text
            font.pixelSize: Theme.fontDisplay
            font.weight: Font.DemiBold
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: root.detail !== "" ? root.detail : "Carregando…"
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }
    }
}
