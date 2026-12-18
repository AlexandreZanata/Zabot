import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Conectar um conector. Com login (`auth: oauth`), o navegador abre na página do serviço e esta
// janela espera a volta; se o navegador não conseguir voltar sozinho, o endereço final pode ser
// colado aqui. Com token (`auth: token`), mostra o passo a passo e os campos do manifesto; se o
// serviço tem ferramenta de linha de comando (`cli`, DEC-99, como o `gh`), o login dela vem antes.
Popup {
    id: root
    property string connectorId: ""
    property var info: ({})
    property string access: "read"
    property string error: ""
    property bool busy: false
    property bool copied: false
    /// Login pela linha de comando (DEC-99): `idle`, `checking`, `login`, `waiting`, `missing`,
    /// `connecting`; e o código de dispositivo para digitar no navegador.
    property string cliStep: "idle"
    property string cliCode: ""
    property string cliUrl: ""
    readonly property var cli: info.cli || null

    readonly property string auth: info.auth || "token"
    readonly property bool byLogin: auth === "oauth"
    readonly property var login: info.login || ({ step: "none", url: "", error: "" })
    readonly property string step: login.step || "none"
    readonly property string problem: error !== "" ? error : (login.error || "")
    /// A conexão está em andamento: login pelo navegador num dos passos ou token sendo conferido.
    readonly property bool connecting: busy || step === "preparing" || step === "waiting"
                                       || step === "finishing"

    function begin() {
        error = ""
        copied = false
        open()
        if (byLogin)
            startLogin()
    }
    function startLogin() {
        error = ""
        address.text = ""
        Connectors.beginLogin(connectorId, access)
    }
    function values() {
        const out = {}
        for (let i = 0; i < fieldRepeater.count; ++i) {
            const item = fieldRepeater.itemAt(i)
            out[item.secret] = item.value
        }
        return out
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 48 : 520)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape

    onClosed: {
        if (byLogin && step !== "none")
            Connectors.cancelLogin(connectorId)
        Connectors.cliCancel()
        cliStep = "idle"
        cliCode = ""
        busy = false
        for (let i = 0; i < fieldRepeater.count; ++i)
            fieldRepeater.itemAt(i).clear()
    }

    Connections {
        target: Connectors
        enabled: root.opened
        function onConnected(id) {
            if (id === root.connectorId)
                root.close()
        }
        function onFailed(message) {
            root.busy = false
            root.error = message
            if (root.cliStep === "connecting")
                root.cliStep = "idle"
        }
        function onCliState(id, state, code, url) {
            if (id !== root.connectorId)
                return
            root.cliStep = state
            root.busy = state === "connecting"
            if (state === "checking" || state === "waiting")
                root.error = ""
            if (code !== "")
                root.cliCode = code
            if (url !== "")
                root.cliUrl = url
        }
    }
    Timer {
        id: copiedTimer
        interval: 1600
        onTriggered: root.copied = false
    }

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

        // O zabot e o app lado a lado, ligados por pontinhos que andam enquanto a conexão está
        // em andamento e ficam parados fora dela (DEC-82).
        Item {
            Layout.fillWidth: true
            implicitHeight: bridge.implicitHeight
            RowLayout {
                id: bridge
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.pad
                Avatar {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    size: 44
                    icon: "flabot"
                }
                Row {
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 6
                    Accessible.role: Accessible.Animation
                    Accessible.name: root.connecting ? "Conectando" : "Parado"
                    Repeater {
                        model: 5
                        Rectangle {
                            id: dot
                            required property int index
                            width: 6
                            height: 6
                            radius: 3
                            color: root.connecting ? Theme.accent : Theme.faint
                            Component.onCompleted: opacity = 0.35
                            SequentialAnimation on opacity {
                                running: root.connecting && root.opened && !Theme.still
                                loops: Animation.Infinite
                                onRunningChanged: if (!running) dot.opacity = 0.35
                                PauseAnimation {
                                    duration: dot.index * 120
                                }
                                NumberAnimation {
                                    to: 1
                                    duration: 240
                                }
                                NumberAnimation {
                                    to: 0.35
                                    duration: 240
                                }
                                PauseAnimation {
                                    duration: (4 - dot.index) * 120 + 160
                                }
                            }
                        }
                    }
                }
                AppLogo {
                    icon: root.info.icon || ""
                    size: 44
                }
            }
            IconButton {
                anchors.right: parent.right
                anchors.top: parent.top
                iconName: "close"
                tip: qsTr("Fechar")
                onClicked: root.close()
            }
        }

        Text {
            Layout.fillWidth: true
            text: "Conectar " + (root.info.name || "")
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            color: Theme.text
            font.pixelSize: Theme.fontHeading
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        // Login pelo navegador.
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.byLogin
            spacing: Theme.pad

            Text {
                Layout.fillWidth: true
                text: "O navegador abre na página do " + (root.info.name || "serviço") + " para você entrar na sua conta e autorizar o zabot. Nenhuma chave é copiada: a autorização volta sozinha para cá."
                textFormat: Text.PlainText
                color: Theme.muted
                font.pixelSize: Theme.fontBody
                lineHeight: 1.25
                wrapMode: Text.Wrap
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: waiting.implicitHeight + 28
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: root.problem !== "" && root.step === "none" ? Theme.danger : Theme.border
                RowLayout {
                    id: waiting
                    x: 14
                    y: 14
                    width: parent.width - 28
                    spacing: Theme.pad
                    TypingDots {
                        Layout.alignment: Qt.AlignVCenter
                        visible: root.step !== "none"
                        running: visible
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.step === "preparing" ? "Preparando o login…"
                            : root.step === "waiting" ? "Aguardando o navegador…"
                            : root.step === "finishing" ? "Concluindo a conexão…"
                            : root.problem !== "" ? root.problem
                            : "O login não está em andamento."
                        textFormat: Text.PlainText
                        color: root.step === "none" && root.problem !== "" ? Theme.danger : Theme.secondary
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                    AppButton {
                        visible: root.step === "none"
                        text: qsTr("Tentar de novo")
                        onClicked: root.startLogin()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.step === "waiting"
                spacing: Theme.gap
                AppButton {
                    kind: "ghost"
                    iconName: "external"
                    text: qsTr("Abrir o navegador de novo")
                    onClicked: Connectors.openLogin(root.connectorId)
                }
                AppButton {
                    kind: "ghost"
                    iconName: root.copied ? "check" : "copy"
                    text: root.copied ? "Link copiado" : "Copiar link"
                    onClicked: {
                        Connectors.copy(root.login.url || "")
                        root.copied = true
                        copiedTimer.restart()
                    }
                }
                Item {
                    Layout.fillWidth: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.step === "waiting"
                spacing: 6
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Endereço do navegador")
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.Medium
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Se, depois de autorizar, o navegador mostrar uma página que não carrega, copie o endereço dela e cole aqui.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    AppTextField {
                        id: address
                        Layout.fillWidth: true
                        placeholderText: qsTr("http://127.0.0.1…")
                        Accessible.name: qsTr("Endereço do navegador")
                        onAccepted: send.clicked()
                    }
                    AppButton {
                        id: send
                        text: qsTr("Enviar")
                        enabled: address.text.trim() !== ""
                        onClicked: {
                            root.error = ""
                            Connectors.finishLogin(root.connectorId, address.text.trim())
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: root.error !== ""
                    text: root.error
                    textFormat: Text.PlainText
                    color: Theme.danger
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
            }
        }

        // Token colado.
        ColumnLayout {
            Layout.fillWidth: true
            visible: !root.byLogin
            spacing: Theme.gap

            // Login pela ferramenta de linha de comando do serviço, quando há.
            Rectangle {
                Layout.fillWidth: true
                visible: root.cli !== null
                implicitHeight: cliColumn.implicitHeight + 2 * Theme.pad
                radius: Theme.radiusLarge
                color: Theme.hover
                ColumnLayout {
                    id: cliColumn
                    anchors.fill: parent
                    anchors.margins: Theme.pad
                    spacing: Theme.gap
                    Text {
                        Layout.fillWidth: true
                        text: root.cliStep === "login"
                              ? "Você ainda não entrou no " + (root.cli ? root.cli.program : "") + " neste computador. Entre pelo navegador: o zabot usa o mesmo login."
                              : root.cliStep === "waiting"
                                ? (root.cliCode !== "" ? "No navegador, digite este código e autorize. A janela continua sozinha quando terminar."
                                                       : "Abrindo o navegador…")
                                : root.cliStep === "missing"
                                  ? "O " + (root.cli ? root.cli.program : "") + " não está instalado neste computador. Instale e volte aqui, ou cole um token abaixo."
                                  : "Já usa o " + (root.cli ? root.cli.program : "") + "? Conecte com o mesmo login, sem criar token."
                        textFormat: Text.PlainText
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.cliStep === "waiting" && root.cliCode !== ""
                        spacing: Theme.gap
                        Text {
                            text: root.cliCode
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontDisplay
                            font.weight: Font.DemiBold
                            font.family: Theme.mono
                            font.letterSpacing: 2
                        }
                        AppButton {
                            kind: "ghost"
                            iconName: root.copied ? "check" : "copy"
                            text: root.copied ? "Copiado" : "Copiar"
                            onClicked: {
                                Connectors.copy(root.cliCode)
                                root.copied = true
                                copiedTimer.restart()
                            }
                        }
                        AppButton {
                            kind: "ghost"
                            iconName: "external"
                            text: qsTr("Abrir de novo")
                            visible: root.cliUrl !== ""
                            onClicked: Connectors.open(root.cliUrl)
                        }
                    }
                    RowLayout {
                        spacing: Theme.gap
                        AppButton {
                            visible: root.cliStep !== "login" && root.cliStep !== "waiting" && root.cliStep !== "missing"
                            kind: "primary"
                            iconName: "terminal"
                            text: root.cliStep === "checking" ? "Verificando…"
                                  : root.cliStep === "connecting" ? "Conectando…"
                                  : (root.cli ? root.cli.label : "")
                            enabled: (root.cliStep === "idle") && Connectors.available
                            onClicked: Connectors.cliConnect(root.connectorId, root.access)
                        }
                        AppButton {
                            visible: root.cliStep === "login" && root.cli !== null && root.cli.canLogin
                            kind: "primary"
                            iconName: "external"
                            text: qsTr("Entrar pelo navegador")
                            onClicked: Connectors.cliLogin(root.connectorId, root.access)
                        }
                        AppButton {
                            visible: root.cliStep === "missing" && root.cli !== null && root.cli.installUrl !== ""
                            kind: "primary"
                            iconName: "external"
                            text: qsTr("Como instalar")
                            onClicked: Connectors.open(root.cli.installUrl)
                        }
                        AppButton {
                            visible: root.cliStep === "waiting" || root.cliStep === "missing" || root.cliStep === "login"
                            kind: "ghost"
                            text: root.cliStep === "waiting" ? "Cancelar login" : "Tentar de novo"
                            onClicked: {
                                if (root.cliStep === "waiting") {
                                    Connectors.cliCancel()
                                    root.cliStep = "idle"
                                    root.cliCode = ""
                                } else {
                                    Connectors.cliConnect(root.connectorId, root.access)
                                }
                            }
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: root.cli !== null
                text: qsTr("ou crie um token")
                horizontalAlignment: Text.AlignHCenter
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }

            Repeater {
                model: root.info.steps || []
                RowLayout {
                    id: stepRow
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: Theme.pad
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        implicitWidth: 22
                        implicitHeight: 22
                        radius: 11
                        color: Theme.hover
                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: stepRow.index + 1
                            color: Theme.secondary
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: stepRow.modelData
                        textFormat: Text.PlainText
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                }
            }
            AppButton {
                visible: (root.info.helpUrl || "") !== ""
                kind: "ghost"
                iconName: "external"
                text: qsTr("Abrir a página do serviço")
                onClicked: Connectors.open(root.info.helpUrl)
            }
            Repeater {
                id: fieldRepeater
                model: root.byLogin ? [] : (root.info.fields || [])
                ColumnLayout {
                    id: field
                    required property var modelData
                    readonly property string secret: modelData.secret
                    readonly property string value: input.text
                    function clear() {
                        input.text = ""
                    }
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.gap
                    spacing: 6
                    Text {
                        text: field.modelData.label
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.Medium
                    }
                    AppTextField {
                        id: input
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: field.modelData.placeholder
                        Accessible.name: field.modelData.label
                    }
                }
            }
            AccessChoice {
                Layout.fillWidth: true
                Layout.topMargin: Theme.gap
                visible: root.info.canWrite === true
                value: root.access
                onPicked: value => root.access = value
            }
            Text {
                Layout.fillWidth: true
                visible: root.error !== ""
                text: root.error
                textFormat: Text.PlainText
                color: Theme.danger
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: Connectors.durable ? "A credencial fica no chaveiro do sistema e nunca é mostrada aos agentes."
                                     : "Sem chaveiro do sistema: a credencial vale só até fechar o zabot."
            color: Connectors.durable ? Theme.faint : Theme.warning
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                kind: "ghost"
                text: qsTr("Cancelar")
                onClicked: root.close()
            }
            AppButton {
                visible: !root.byLogin
                kind: "primary"
                text: root.busy ? "Conectando…" : "Conectar"
                enabled: !root.busy && Connectors.available
                onClicked: {
                    root.error = ""
                    root.busy = true
                    Connectors.connectTo(root.connectorId, root.values(), root.access)
                }
            }
        }
    }
}
