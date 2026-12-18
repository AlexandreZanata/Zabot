pragma Singleton
import QtQuick
import Zabot

// Tokens visuais do app: cores, espaçamentos, raios, tipografia e movimento. Componentes não usam
// cor solta (DEC-163): toda cor sai daqui. As cores vêm do tema escolhido em `App` (DEC-210: os
// embutidos escuro, o de fábrica, e claro, ou um arquivo do dono), com um modo de contraste alto,
// a escala do texto e o movimento reduzido também escolhidos pelo dono.
QtObject {
    // Uma página do navegador interno está à vista (DEC-94). Qualquer animação contínua na janela
    // corta pela metade os quadros do Chromium (medido: 51 → 25 por segundo), então as animações
    // que repetem sem fim param ou viram passos por `Timer`, que não prende o laço de animação.
    property bool calm: false
    /// O navegador cobre a janela inteira: o resto da tela some e para de desenhar.
    property bool covered: false

    /// Tema claro em uso (escolha do dono ou do sistema).
    readonly property bool light: App.light
    /// Contraste alto: textos secundários e bordas mais fortes.
    readonly property bool contrast: App.highContrast
    /// Movimento reduzido (DEC-163): animações decorativas param e transições ficam instantâneas.
    readonly property bool still: App.reducedMotion
    /// Duração de uma transição curta; zero com movimento reduzido.
    readonly property int quick: still ? 0 : 120
    readonly property int smooth: still ? 0 : 220

    /// Paleta do tema em uso (DEC-210): token -> cor, lida de JSON (os embutidos escuro e claro
    /// e os da pasta `<dados>/themes`), já com o contraste alto aplicado quando escolhido. O
    /// arquivo pode herdar de um embutido e trocar só alguns tokens; a validação, a herança e a
    /// conferência de contraste ficam no C++ (`theme_palette`).
    readonly property var colors: App.palette

    // Planos, do mais fundo ao mais alto.
    readonly property color frame: colors.frame
    readonly property color bg: colors.bg
    readonly property color sidebar: colors.sidebar
    readonly property color sheet: colors.sheet
    readonly property color surface: colors.surface
    readonly property color raised: colors.raised
    readonly property color hover: colors.hover
    readonly property color pressed: colors.pressed
    readonly property color border: colors.border
    readonly property color borderStrong: colors.borderStrong

    // Texto. Contraste mínimo de 4,5:1 sobre `bg`, `surface` e `raised` em todos os tons
    // (auditoria 8 item 24); um tema do dono que fique abaixo disso aparece com aviso em Aparência.
    readonly property color text: colors.text
    readonly property color secondary: colors.secondary
    readonly property color muted: colors.muted
    readonly property color faint: colors.faint
    readonly property color placeholder: colors.placeholder

    readonly property color accent: colors.accent
    readonly property color accentText: colors.accentText
    readonly property color unread: colors.unread
    readonly property color danger: colors.danger
    readonly property color warning: colors.warning
    readonly property color success: colors.success
    // Botão principal: o oposto do fundo.
    readonly property color primary: colors.primary
    readonly property color primaryText: colors.primaryText
    readonly property color primaryHover: colors.primaryHover
    readonly property color primaryDown: colors.primaryDown
    // Selo das letras do cartão de pergunta.
    readonly property color badge: colors.badge
    readonly property color badgeText: colors.badgeText
    readonly property color spark: colors.spark
    readonly property color ownerBubble: colors.ownerBubble
    // Fundos possíveis para as mensagens de um agente ("" é o padrão do tema).
    readonly property var chatColors: App.chatColors

    // Tokens semânticos (antes eram cores soltas nos componentes, DEC-163).
    /// Texto e seleção sobre a cor do agente ou o azul de destaque.
    readonly property color textOnAccent: colors.textOnAccent
    readonly property color selectionOnAccent: colors.selectionOnAccent
    /// Texto sobre o verde de sucesso e sobre o selo escolhido.
    readonly property color textOnSuccess: colors.textOnSuccess
    /// Texto sobre o azul claro do selo de contagem.
    readonly property color textOnUnread: colors.textOnUnread
    /// Fundo esmaecido atrás de um diálogo.
    readonly property color scrim: colors.scrim
    /// Fundo leve de um aviso (faixa e cartão de aprovação, cartões do zabot).
    readonly property color warningTint: Qt.rgba(warning.r, warning.g, warning.b, light ? 0.10 : 0.12)
    readonly property color accentTint: Qt.rgba(accent.r, accent.g, accent.b, 0.12)
    /// Console do terminal: escuro nos dois temas embutidos, como um terminal.
    readonly property color terminalBg: colors.terminalBg
    readonly property color terminalText: colors.terminalText
    readonly property color terminalSelection: colors.terminalSelection
    /// Código QR: preto no branco, em qualquer tema (o leitor do celular precisa do contraste).
    /// Não é token de tema (DEC-210).
    readonly property color qrInk: "#000000"
    readonly property color qrPaper: "#ffffff"
    /// Marcas de terceiros (cores do próprio serviço): também fora dos temas.
    readonly property color whatsappBrand: "#25d366"
    readonly property color telegramBrand: "#2aabee"
    readonly property color discordBrand: "#5865f2"
    /// Cor de um agente novo.
    readonly property color defaultBotColor: colors.defaultBotColor

    readonly property int radiusSmall: 8
    readonly property int radius: 12
    readonly property int radiusLarge: 16
    readonly property int radiusBubble: 22

    readonly property int gap: 8
    readonly property int pad: 12
    readonly property int padLarge: 20

    /// Escala do texto escolhida pelo dono (auditoria 8 item 24).
    readonly property real scale: App.textScale
    function px(size) {
        return Math.round(size * scale)
    }
    readonly property int fontMicro: px(10)
    readonly property int fontTiny: px(11)
    readonly property int fontCaption: px(12)
    readonly property int fontSmall: px(13)
    readonly property int fontBody: px(14)
    readonly property int fontChat: px(15)
    readonly property int fontTitle: px(16)
    readonly property int fontHeading: px(18)
    readonly property int fontDisplay: px(24)
    readonly property int fontHero: px(34)
    // Fonte de código: nome lógico que o app resolve para a monoespaçada que existir na máquina.
    readonly property string mono: "zabot mono"

    // `#rrggbb` sem o `#`, para as URLs dos provedores de imagem.
    function hex(c) {
        return String(c).replace("#", "").slice(-6)
    }
    function icon(name, c) {
        return "image://icon/" + name + "/" + hex(c === undefined ? text : c)
    }

    // Cor de marca de cada logo de app (as cores públicas das marcas, as mesmas do Simple Icons).
    // Marcas pretas (X, GitHub, Vercel, Notion) usam a cor do texto, para não sumirem no tema
    // escuro.
    readonly property var brandColors: ({
        "discord": "#5865f2",
        "telegram": "#26a5e4",
        "whatsapp": "#25d366",
        "gitlab": "#fc6d26",
        "linear": "#5e6ad2",
        "figma": "#f24e1e",
        "canva": "#00c4cc",
        "cloudflare": "#f38020",
        "obsidian": "#7c3aed",
        "hostinger": "#673de6",
        "claude": "#d97757",
        "gemini": "#4d8df7"
    })
    /// A cor da marca `name` (sem o prefixo `logo-`) ou a do texto.
    function brand(name) {
        const c = brandColors[name]
        return c === undefined ? text : c
    }
}
