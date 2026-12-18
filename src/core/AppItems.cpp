#include "AppItems.h"
#include "MarkdownSupport.h"
#include "Util.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStyleHints>
#include <QUrl>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QTimer>
#include <QDebug>

namespace zabot {

// Test-only update hooks (never set in production runs): a fake candidate version,
// a fake pkexec program, no-op restart and simulated busy count let the available ->
// downloading -> ready -> restart/cancel flow be exercised without touching the real APT.

// ===========================================================================
// UiState
// ===========================================================================
UiState::UiState(QObject *parent)
    : QObject(parent), m_path(dataDir() + "/ui-state.json")
{
    load();
}

void UiState::load()
{
    const QJsonDocument doc = readJsonFile(m_path);
    m_state = doc.isObject() ? doc.object() : QJsonObject();
}

QVariant UiState::value(const QString &key, const QVariant &fallback) const
{
    if (!m_state.contains(key))
        return fallback;
    const QVariant v = m_state.value(key).toVariant();
    if (fallback.isValid() && v.typeId() != fallback.typeId() && fallback.typeId() != QMetaType::QVariant) {
        // Keep stored JSON value; QML converts basic types. Arrays/bools are returned as stored.
        if (fallback.typeId() == QMetaType::Bool && !v.canConvert<bool>())
            return fallback;
    }
    return v;
}

void UiState::setValue(const QString &key, const QVariant &value)
{
    const QJsonValue old = m_state.value(key);
    const QJsonValue nv = QJsonValue::fromVariant(value);
    if (old == nv)
        return;
    m_state.insert(key, nv);
    writeJsonFile(m_path, m_state);
}

void UiState::navigate(const QString &area, const QString &section)
{
    emit navigateRequested(area, section);
}

// ===========================================================================
// AppSingleton
// ===========================================================================
AppSingleton::AppSingleton(QObject *parent)
    : QObject(parent), m_prefsPath(dataDir() + "/prefs.json")
{
    loadPrefs();
    reloadAll();
    if (auto *hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
            if (m_theme == QLatin1String("system")) {
                reloadAll();
                emit changed();
            }
        });
    }
}

void AppSingleton::loadPrefs()
{
    const QJsonDocument doc = readJsonFile(m_prefsPath);
    if (!doc.isObject())
        return;
    const QJsonObject o = doc.object();
    m_theme = o.value("theme").toString(m_theme);
    m_contrast = o.value("contrast").toString(m_contrast);
    m_textScale = o.value("textScale").toDouble(m_textScale);
    m_motion = o.value("motion").toString(m_motion);
    m_language = o.value("language").toString(m_language);
    m_onboarded = o.value("onboarded").toBool(m_onboarded);
}

void AppSingleton::savePrefs()
{
    QJsonObject o;
    o.insert("theme", m_theme);
    o.insert("contrast", m_contrast);
    o.insert("textScale", m_textScale);
    o.insert("motion", m_motion);
    o.insert("language", m_language);
    o.insert("onboarded", m_onboarded);
    writeJsonFile(m_prefsPath, o);
}

QString AppSingleton::themesDir() const
{
    const QString d = dataDir() + "/themes";
    QDir().mkpath(d);
    return d;
}

QString AppSingleton::browserDataDir() const
{
    const QString d = dataDir() + "/browser";
    QDir().mkpath(d);
    return d;
}

bool AppSingleton::reducedMotion() const
{
    if (m_motion == QLatin1String("reduced"))
        return true;
    if (m_motion == QLatin1String("full"))
        return false;
    const QByteArray env = qgetenv("ZABOT_REDUCED_MOTION");
    return !env.isEmpty() && env != "0" && env != "false";
}

QJsonObject AppSingleton::builtinTheme(bool lightTheme) const
{
    const QString path = QStringLiteral(":/assets/themes/%1.json").arg(lightTheme ? "light" : "dark");
    const QJsonDocument doc = QJsonDocument::fromJson(readResource(path));
    return doc.isObject() ? doc.object() : QJsonObject();
}

AppSingleton::LoadedTheme AppSingleton::resolveTheme(const QJsonObject &file, const QString &id, bool builtin) const
{
    LoadedTheme out;
    out.id = id;
    out.builtin = builtin;
    out.name = file.value("name").toString(id);
    out.usable = true;

    bool baseLight = builtin ? (id == QLatin1String("light")) : file.value("light").toBool(false);
    if (!builtin && file.value("base").toString() == QLatin1String("light"))
        baseLight = true;
    out.light = baseLight;

    QJsonObject base = builtinTheme(baseLight);
    out.colors = base.value("colors").toObject();
    out.highContrast = base.value("highContrast").toObject();
    out.chatColors = base.value("chatColors").toArray();

    const QJsonObject colors = file.value("colors").toObject();
    for (auto it = colors.begin(); it != colors.end(); ++it)
        out.colors.insert(it.key(), it.value());
    const QJsonObject hc = file.value("highContrast").toObject();
    for (auto it = hc.begin(); it != hc.end(); ++it)
        out.highContrast.insert(it.key(), it.value());
    if (file.contains("chatColors"))
        out.chatColors = file.value("chatColors").toArray();

    if (!file.isEmpty() && file.value("format").isDouble() && file.value("format").toInt() != 1) {
        out.usable = false;
        out.warnings << QStringLiteral("formato de tema desconhecido");
    }
    return out;
}

void AppSingleton::reloadAll()
{
    m_loaded.clear();

    // Builtins.
    {
        QJsonObject dark = builtinTheme(false);
        dark.insert("id", "dark");
        m_loaded.append(resolveTheme(dark, "dark", true));
    }
    {
        QJsonObject light = builtinTheme(true);
        light.insert("id", "light");
        m_loaded.append(resolveTheme(light, "light", true));
    }

    // Owner themes from <data>/themes/*.json.
    QDir dir(themesDir());
    const QStringList files = dir.entryList({ "*.json" }, QDir::Files, QDir::Name);
    for (const QString &fn : files) {
        const QString id = QFileInfo(fn).completeBaseName();
        if (id == "dark" || id == "light")
            continue;
        const QJsonDocument doc = readJsonFile(dir.filePath(fn));
        if (!doc.isObject()) {
            LoadedTheme bad;
            bad.id = id;
            bad.name = id;
            bad.usable = false;
            bad.warnings << QStringLiteral("JSON inválido");
            m_loaded.append(bad);
            continue;
        }
        m_loaded.append(resolveTheme(doc.object(), id, false));
    }

    m_themes.clear();
    for (const LoadedTheme &t : m_loaded) {
        QVariantMap m;
        m.insert("id", t.id);
        m.insert("name", t.name);
        m.insert("builtin", t.builtin);
        m.insert("light", t.light);
        m.insert("usable", t.usable);
        m.insert("warnings", t.warnings);
        QVariantList sw;
        const QStringList keys = { "bg", "surface", "raised", "accent", "text", "unread" };
        for (const QString &k : keys)
            sw << t.colors.value(k).toString();
        m.insert("swatches", sw);
        m_themes.append(m);
    }
    emit themesChanged();
    applyPalette();
}

void AppSingleton::applyPalette()
{
    bool isLight = false;
    const LoadedTheme *chosen = nullptr;

    QString wanted = m_theme;
    if (wanted == QLatin1String("system")) {
        isLight = QGuiApplication::styleHints()
                && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light;
        wanted = isLight ? QStringLiteral("light") : QStringLiteral("dark");
    }

    for (const LoadedTheme &t : m_loaded) {
        if (t.id == wanted && t.usable) {
            chosen = &t;
            break;
        }
    }
    if (!chosen) {
        for (const LoadedTheme &t : m_loaded) {
            if (t.id == (isLight ? "light" : "dark")) {
                chosen = &t;
                break;
            }
        }
    }
    if (!chosen)
        return;

    isLight = chosen->light;
    QJsonObject colors = chosen->colors;

    // High contrast overrides.
    if (m_contrast == QLatin1String("high")) {
        const QJsonObject hc = chosen->highContrast;
        for (auto it = hc.begin(); it != hc.end(); ++it)
            colors.insert(it.key(), it.value());
    }

    // Resolve "@token" aliases.
    auto resolve = [&colors](const QString &key) {
        QString value = colors.value(key).toString();
        for (int depth = 0; depth < 5 && value.startsWith('@'); ++depth) {
            const QString ref = value.mid(1);
            if (!colors.contains(ref))
                break;
            value = colors.value(ref).toString();
        }
        return value;
    };

    QVariantMap palette;
    for (auto it = colors.begin(); it != colors.end(); ++it)
        palette.insert(it.key(), resolve(it.key()));

    // Sensible fallbacks for tokens an owner theme may omit.
    const QPair<QString, QString> fallbacks[] = {
        { "frame", "#0d0d0d" }, { "bg", "#1a1a1a" }, { "sidebar", "#1a1a1a" },
        { "sheet", "#141414" }, { "surface", "#212121" }, { "raised", "#242424" },
        { "hover", "#2a2a2a" }, { "pressed", "#333333" }, { "border", "#262626" },
        { "borderStrong", "#333335" }, { "text", "#ffffff" }, { "secondary", "#dcdcdc" },
        { "muted", "#a3a3a3" }, { "faint", "#8f8f8f" }, { "placeholder", "#8f8f8f" },
        { "accent", "#0a72e6" }, { "accentText", "#ffffff" }, { "unread", "#74b9ff" },
        { "danger", "#fd2f3b" }, { "warning", "#ff9412" }, { "success", "#31cf76" },
        { "primary", "#ffffff" }, { "primaryText", "#141414" }, { "primaryHover", "#ececec" },
        { "primaryDown", "#d0d0d0" }, { "badge", "#1f3a40" }, { "badgeText", "#8ad8e6" },
        { "spark", "#e8825a" }, { "ownerBubble", "#2a2a2a" }, { "textOnAccent", "#ffffff" },
        { "selectionOnAccent", "#40000000" }, { "textOnSuccess", "#07130c" },
        { "textOnUnread", "#07131f" }, { "scrim", "#99000000" }, { "terminalBg", "#121212" },
        { "terminalText", "#d4d4d4" }, { "terminalSelection", "#264f78" },
        { "defaultBotColor", "#fc5f4d" }
    };
    for (const auto &fb : fallbacks) {
        if (!palette.contains(fb.first) || palette.value(fb.first).toString().isEmpty())
            palette.insert(fb.first, fb.second);
    }

    m_light = isLight;
    m_palette = palette;
    m_chatColors = chosen->chatColors.toVariantList();
    emit paletteChanged();
    emit changed();
}

void AppSingleton::setTheme(const QString &v) { if (m_theme == v) return; m_theme = v; savePrefs(); applyPalette(); }
void AppSingleton::setContrast(const QString &v) { if (m_contrast == v) return; m_contrast = v; savePrefs(); applyPalette(); }
void AppSingleton::setTextScale(double v)
{
    v = qBound(0.8, v, 2.0);
    if (qFuzzyCompare(m_textScale, v)) return;
    m_textScale = v;
    savePrefs();
    emit changed();
}
void AppSingleton::setMotion(const QString &v) { if (m_motion == v) return; m_motion = v; savePrefs(); emit changed(); }
void AppSingleton::setLanguage(const QString &v) { if (m_language == v) return; m_language = v; savePrefs(); emit changed(); }

bool AppSingleton::firstRun() const
{
    if (m_onboarded)
        return false;
    if (m_ui && m_ui->value("ui.onboarded", false).toBool())
        return false;
    return true;
}

void AppSingleton::setOnboarded()
{
    if (!firstRun())
        return;
    m_onboarded = true;
    if (m_ui)
        m_ui->setValue("ui.onboarded", true);
    savePrefs();
    emit firstRunChanged();
    emit changed();
}

void AppSingleton::openThemesFolder()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(themesDir()));
}

void AppSingleton::reloadThemes()
{
    reloadAll();
    emit changed();
}

// ===========================================================================
// Background
// ===========================================================================
BackgroundSingleton::BackgroundSingleton(QObject *parent) : QObject(parent)
{
    const QJsonDocument doc = readJsonFile(dataDir() + "/background.json");
    if (doc.isObject()) {
        m_keep = doc.object().value("keepRunning").toBool(false);
        m_autostart = doc.object().value("autostart").toBool(false);
    }
}

static void saveBackground(bool keep, bool autostart)
{
    QJsonObject o;
    o.insert("keepRunning", keep);
    o.insert("autostart", autostart);
    writeJsonFile(dataDir() + "/background.json", o);
}

void BackgroundSingleton::setKeepRunning(bool v)
{
    if (m_keep == v) return;
    m_keep = v;
    saveBackground(m_keep, m_autostart);
    emit changed();
}

void BackgroundSingleton::setAutostart(bool v)
{
    if (m_autostart == v) return;
    m_autostart = v;
    saveBackground(m_keep, m_autostart);
    // Best-effort XDG autostart entry.
    const QString autostartDir = QDir::homePath() + "/.config/autostart";
    const QString desktop = autostartDir + "/zabot.desktop";
    if (v) {
        QDir().mkpath(autostartDir);
        QFile f(desktop);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            const QString exe = QCoreApplication::applicationFilePath();
            f.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=zabot\nExec=%1\nX-GNOME-Autostart-enabled=true\n").arg(exe).toUtf8());
        }
    } else {
        QFile::remove(desktop);
    }
    emit changed();
}

void BackgroundSingleton::quit()
{
    QCoreApplication::quit();
}

// ===========================================================================
// UpdatesViewModel
// ===========================================================================
UpdatesViewModel::UpdatesViewModel(QObject *parent, QObject *busySource)
    : QObject(parent), m_busySource(busySource)
{
    const bool hasApt = !QStandardPaths::findExecutable("apt-cache").isEmpty()
            && QFileInfo::exists(QStringLiteral("/var/lib/dpkg/status"));
    m_available = hasApt;
    m_canApply = hasApt && !QStandardPaths::findExecutable("pkexec").isEmpty()
            && !QStandardPaths::findExecutable("apt-get").isEmpty()
            && QCoreApplication::applicationFilePath().startsWith(QLatin1String("/opt/zabot/"));
    if (qEnvironmentVariableIsSet("ZABOT_TEST_UPDATE_PKEXEC"))
        m_canApply = hasApt;
    if (hasApt) {
        m_detail = QStringLiteral("As atualizações chegam pelo APT do sistema.");
        // Detecta um rollback deixado pelo instalador (update-rollback.json).
        const QJsonDocument rb = readJsonFile(dataDir() + QStringLiteral("/update-rollback.json"));
        if (rb.isObject()) {
            m_rolledBack = rb.object().value("version").toString();
            QFile::remove(dataDir() + QStringLiteral("/update-rollback.json"));
            qInfo() << "[updates-test] rolledBack=" << m_rolledBack;
        }
    } else {
        m_phase = QStringLiteral("unsupported");
        m_detail = QStringLiteral("Este build não tem servidor de atualização configurado.");
    }
    m_restartTimer = new QTimer(this);
    m_restartTimer->setInterval(3000);
    connect(m_restartTimer, &QTimer::timeout, this, [this]() {
        if (m_restartWhenIdle && m_phase == QLatin1String("ready") && busy() <= 0) {
            m_restartTimer->stop();
            restartNow();
        }
    });
    if (hasApt) {
        QTimer::singleShot(2000, this, [this]() { if (m_phase == QLatin1String("idle")) check(); });
        QTimer *periodic = new QTimer(this);
        periodic->setInterval(6 * 60 * 60 * 1000);
        connect(periodic, &QTimer::timeout, this, [this]() { check(); });
        periodic->start();
    }
}

int UpdatesViewModel::busy() const
{
    if (qEnvironmentVariableIsSet("ZABOT_TEST_UPDATE_BUSY"))
        return 1;
    if (!m_busySource)
        return 0;
    int n = 0;
    if (QMetaObject::invokeMethod(m_busySource, "busyCount", Q_RETURN_ARG(int, n)))
        return n;
    return 0;
}

void UpdatesViewModel::setAutoDownload(bool v)
{
    if (m_autoDownload == v) return;
    m_autoDownload = v;
    emit changed();
}

void UpdatesViewModel::setChannel(const QString &v)
{
    if (m_channel == v) return;
    m_channel = v;
    emit changed();
}

void UpdatesViewModel::restart(bool force)
{
    if (m_phase != QLatin1String("ready")) {
        emit failed(QStringLiteral("Não há atualização pronta para instalar."));
        return;
    }
    if (!force && busy() > 0) {
        m_restartWhenIdle = true;
        m_restartTimer->start();
        emit changed();
        return;
    }
    restartNow();
}

void UpdatesViewModel::restartNow()
{
    m_restartWhenIdle = false;
    if (m_restartTimer)
        m_restartTimer->stop();
    if (qEnvironmentVariableIsSet("ZABOT_TEST_UPDATE_RESTART_NOOP")) {
        // Test only: record the restart instead of relaunching the app.
        QJsonObject marker;
        marker.insert("program", QCoreApplication::applicationFilePath());
        marker.insert("args", QJsonArray::fromStringList(QCoreApplication::arguments()));
        marker.insert("at", double(nowMs()));
        writeJsonFile(dataDir() + QStringLiteral("/update-restart.json"), marker);
        qInfo() << "[updates-test] restart-noop phase=" << m_phase;
        emit changed();
        return;
    }
    const QString program = QCoreApplication::applicationFilePath();
    const QStringList args = QCoreApplication::arguments().mid(1);
    if (QProcess::startDetached(program, args))
        QCoreApplication::quit();
    else
        emit failed(QStringLiteral("Não foi possível reiniciar o zabot."));
}

void UpdatesViewModel::dismissBanner() { if (!m_bannerDismissed) { m_bannerDismissed = true; emit changed(); } }

void UpdatesViewModel::download()
{
    if (m_phase != QLatin1String("available") || m_candidate.isEmpty())
        return;
    if (!m_canApply) {
        m_phase = QStringLiteral("failed");
        m_detail = QStringLiteral("Este build não aplica atualizações pelo próprio app; use o Atualizador de Programas do sistema.");
        emit failed(m_detail);
        emit changed();
        return;
    }
    m_phase = QStringLiteral("downloading");
    m_progress = 0.0;
    m_progressText = QStringLiteral("Baixando e instalando pelo APT…");
    m_detail = QStringLiteral("Instalando a versão %1…").arg(m_latest);
    emit changed();
    if (m_upgradeProc) {
        m_upgradeProc->disconnect(this);
        m_upgradeProc->deleteLater();
    }
    m_upgradeProc = new QProcess(this);
    connect(m_upgradeProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus) {
        const QString err = QString::fromUtf8(m_upgradeProc->readAllStandardError()).trimmed();
        m_upgradeProc->deleteLater();
        m_upgradeProc = nullptr;
        if (code == 0) {
            m_phase = QStringLiteral("ready");
            m_progress = 1.0;
            m_progressText = QString();
            m_detail = QStringLiteral("Versão %1 pronta para instalar. Reinicie para usar.").arg(m_latest);
            m_checkedText = QStringLiteral("Verificado agora");
            qInfo() << "[updates-test] phase=ready latest=" << m_latest;
        } else {
            m_phase = QStringLiteral("failed");
            m_progressText = QString();
            m_detail = err.isEmpty() ? QStringLiteral("Não foi possível instalar a atualização pelo APT.")
                                     : QStringLiteral("Não foi possível instalar a atualização: %1").arg(err.left(300));
            emit failed(m_detail);
        }
        emit changed();
    });
    connect(m_upgradeProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_phase = QStringLiteral("failed");
        m_progressText = QString();
        m_detail = QStringLiteral("Não foi possível iniciar a troca de versão.");
        if (m_upgradeProc) {
            m_upgradeProc->deleteLater();
            m_upgradeProc = nullptr;
        }
        emit failed(m_detail);
        emit changed();
    });
    const QString pkexec = qEnvironmentVariable("ZABOT_TEST_UPDATE_PKEXEC", QStringLiteral("pkexec"));
    qInfo() << "[updates-test] phase=downloading pkexec=" << pkexec << "latest=" << m_latest;
    m_upgradeProc->start(pkexec,
                         { QStringLiteral("apt-get"), QStringLiteral("install"), QStringLiteral("-y"),
                           QStringLiteral("--only-upgrade"), QStringLiteral("zabot") });
}
static QList<int> versionNumbers(const QString &v)
{
    QList<int> parts;
    const QString core = v.section('-', 0, 0);
    for (const QString &p : core.split('.'))
        parts << p.toInt();
    while (parts.size() < 3)
        parts << 0;
    return parts;
}

static bool versionGreater(const QString &a, const QString &b)
{
    const QList<int> va = versionNumbers(a);
    const QList<int> vb = versionNumbers(b);
    for (int i = 0; i < qMax(va.size(), vb.size()); ++i) {
        const int x = va.value(i, 0);
        const int y = vb.value(i, 0);
        if (x != y)
            return x > y;
    }
    return false;
}

void UpdatesViewModel::check()
{
    if (m_phase == QLatin1String("checking") || m_phase == QLatin1String("downloading") || m_phase == QLatin1String("applying"))
        return;
    m_phase = QStringLiteral("checking");
    m_detail = QStringLiteral("Procurando atualizações…");
    m_checkedText.clear();
    emit changed();
    QTimer::singleShot(120, this, [this]() {
        QString candidate, installed;
        QProcess proc;
        proc.start(QStringLiteral("apt-cache"), { QStringLiteral("policy"), QStringLiteral("zabot") });
        if (proc.waitForFinished(2500) && proc.exitCode() == 0) {
            const QString out = QString::fromUtf8(proc.readAllStandardOutput());
            for (const QString &line : out.split('\n')) {
                const QString t = line.trimmed();
                if (t.startsWith(QLatin1String("Candidate:")))
                    candidate = t.mid(10).trimmed();
                else if (t.startsWith(QLatin1String("Installed:")))
                    installed = t.mid(10).trimmed();
            }
        }
        if (qEnvironmentVariableIsSet("ZABOT_TEST_UPDATE_CANDIDATE"))
            candidate = qEnvironmentVariable("ZABOT_TEST_UPDATE_CANDIDATE");
        m_checkedText = QStringLiteral("Verificado agora");
        m_candidate = candidate != QLatin1String("(none)") ? candidate : QString();
        if (!candidate.isEmpty() && candidate != QLatin1String("(none)") && versionGreater(candidate, current())) {
            m_latest = candidate.section('-', 0, 0);
            m_phase = QStringLiteral("available");
            m_detail = QStringLiteral("A versão %1 está disponível.").arg(m_latest);
            qInfo() << "[updates-test] phase=available latest=" << m_latest << "candidate=" << candidate;
        } else {
            m_latest = current();
            m_candidate.clear();
            m_phase = QStringLiteral("up_to_date");
            m_detail = QStringLiteral("Você está na versão mais recente.");
            if (installed.isEmpty() && candidate.isEmpty()) {
                m_available = false;
                m_phase = QStringLiteral("unsupported");
                m_detail = QStringLiteral("Este build não tem servidor de atualização configurado.");
            }
        }
        emit changed();
    });
}
void UpdatesViewModel::cancelRestart()
{
    if (!m_restartWhenIdle)
        return;
    qInfo() << "[updates-test] restart cancelled";
    m_restartWhenIdle = false;
    if (m_restartTimer)
        m_restartTimer->stop();
    emit changed();
}
void UpdatesViewModel::openNotes() {}

// ===========================================================================
// Attention
// ===========================================================================
AttentionSingleton::AttentionSingleton(QObject *parent) : QObject(parent)
{
    const QJsonDocument doc = readJsonFile(dataDir() + "/attention.json");
    if (doc.isObject())
        m_levels = doc.object().toVariantMap();
}

QString AttentionSingleton::level(const QString &botId) const
{
    return m_levels.value(botId, QStringLiteral("everything")).toString();
}

void AttentionSingleton::setLevel(const QString &botId, const QString &level)
{
    if (this->level(botId) == level)
        return;
    m_levels.insert(botId, level);
    writeJsonFile(dataDir() + "/attention.json", QJsonObject::fromVariantMap(m_levels));
    ++m_revision;
    emit revisionChanged();
}

// ===========================================================================
// AgentFolders
// ===========================================================================
AgentFoldersViewModel::AgentFoldersViewModel(QObject *parent) : QObject(parent)
{
    load();
}

void AgentFoldersViewModel::load()
{
    m_folders.clear();
    const QJsonDocument doc = readJsonFile(dataDir() + "/agent-folders.json");
    if (doc.isArray()) {
        for (const QJsonValue &v : doc.array()) {
            const QJsonObject o = v.toObject();
            const QString p = o.value("path").toString(v.toString());
            if (!p.isEmpty())
                m_folders << p;
        }
    }
}

void AgentFoldersViewModel::save()
{
    QJsonArray arr;
    for (const QString &p : m_folders) {
        QJsonObject o;
        o.insert("path", p);
        arr.append(o);
    }
    writeJsonFile(dataDir() + "/agent-folders.json", QJsonDocument(arr));
}

QVariantList AgentFoldersViewModel::entries() const
{
    QVariantList out;
    for (const QString &p : m_folders) {
        QVariantMap m;
        m.insert("path", p);
        m.insert("name", QFileInfo(p).fileName().isEmpty() ? p : QFileInfo(p).fileName());
        out << m;
    }
    return out;
}

QString AgentFoldersViewModel::deniedFolder(const QString &text) const
{
    static const QRegularExpression re(QStringLiteral("(?:pasta|diret[oó]rio|folder|directory)\\s+[\"']?((?:/|~)[^\\s\"']+)"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    if (!m.hasMatch())
        return QString();
    QString p = m.captured(1);
    if (p.startsWith('~'))
        p = QDir::homePath() + p.mid(1);
    if (m_folders.contains(p))
        return QString();
    return p;
}

bool AgentFoldersViewModel::add(const QString &path)
{
    QString p = path;
    if (p.startsWith("file://"))
        p = QUrl(p).toLocalFile();
    if (p.startsWith('~'))
        p = QDir::homePath() + p.mid(1);
    p = QDir::cleanPath(p);
    if (p.isEmpty() || !QFileInfo(p).isDir()) {
        emit failed(QStringLiteral("Pasta inválida: %1").arg(path));
        return false;
    }
    if (!m_folders.contains(p)) {
        m_folders << p;
        save();
        ++m_revision;
        emit changed();
    }
    return true;
}

void AgentFoldersViewModel::reload()
{
    load();
    emit changed();
}

void AgentFoldersViewModel::remove(const QString &path)
{
    const int i = m_folders.indexOf(path);
    if (i < 0)
        return;
    m_folders.removeAt(i);
    save();
    ++m_revision;
    emit changed();
}

// ===========================================================================
// Actions
// ===========================================================================
ActionsSingleton::ActionsSingleton(QObject *parent) : QObject(parent) {}

QString ActionsSingleton::relativePath(const QString &base, const QString &path) const
{
    if (base.isEmpty())
        return path;
    const QString rel = QDir(base).relativeFilePath(path);
    return rel.startsWith("..") ? path : rel;
}

void ActionsSingleton::openFolder(const QString &path)
{
    QString p = path;
    if (p.startsWith("file://"))
        p = QUrl(p).toLocalFile();
    if (p.isEmpty()) p = dataDir();
    QDesktopServices::openUrl(QUrl::fromLocalFile(p));
}

void ActionsSingleton::openFile(const QString &path)
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void ActionsSingleton::reveal(const QString &path)
{
    const QFileInfo fi(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
}

void ActionsSingleton::copy(const QString &text)
{
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
}

QString ActionsSingleton::webAddress(const QString &text) const
{
    const QString t = text.trimmed();
    if (t.startsWith("http://") || t.startsWith("https://"))
        return t;
    if (t.contains('.') && !t.contains(' '))
        return QStringLiteral("https://") + t;
    return QString();
}

void ActionsSingleton::askOpen(const QString &address)
{
    const QString url = webAddress(address);
    if (url.isEmpty()) {
        emit notice(QStringLiteral("Endereço inválido: %1").arg(address));
        return;
    }
    const QString host = QUrl(url).host();
    emit linkRequested(url, host);
}

void ActionsSingleton::openWeb(const QString &address)
{
    const QString url = webAddress(address);
    if (url.isEmpty()) {
        emit notice(QStringLiteral("Endereço inválido: %1").arg(address));
        return;
    }
    QDesktopServices::openUrl(QUrl(url));
}

void ActionsSingleton::openTerminal(const QString &path)
{
    QString dir = path;
    if (dir.startsWith("file://"))
        dir = QUrl(dir).toLocalFile();
    if (dir.isEmpty())
        dir = QDir::homePath();
    const QStringList terminals = { "x-terminal-emulator", "gnome-terminal", "konsole", "xterm" };
    for (const QString &term : terminals) {
        const QString exe = QStandardPaths::findExecutable(term);
        if (exe.isEmpty())
            continue;
        QStringList args;
        if (term == "gnome-terminal" || term == "x-terminal-emulator")
            args << "--working-directory" << dir;
        else if (term == "konsole")
            args << "--workdir" << dir;
        else {
            if (!QProcess::startDetached(exe, {}, dir))
                continue;
            return;
        }
        if (QProcess::startDetached(exe, args))
            return;
    }
    emit notice(QStringLiteral("Nenhum terminal encontrado."));
}

static QVariantMap computePreview(const QString &path, MarkdownSupport *markdown)
{
    QVariantMap out;
    QString localPath = path;
    if (localPath.startsWith(QStringLiteral("file://")))
        localPath = QUrl(localPath).toLocalFile();
    const QFileInfo fi(localPath);
    out.insert("path", fi.absoluteFilePath());
    out.insert("name", fi.fileName());
    out.insert("suffix", fi.suffix().toLower());
    out.insert("folder", fi.absolutePath());
    out.insert("truncated", false);
    if (!fi.exists() || !fi.isFile()) {
        out.insert("kind", "missing");
        out.insert("size", 0);
        out.insert("text", QString());
        return out;
    }
    const qint64 size = fi.size();
    out.insert("size", double(size));
    out.insert("modified", fi.lastModified().toString(QStringLiteral("dd/MM/yyyy HH:mm")));
    const QString suffix = fi.suffix().toLower();
    const bool isImage = QStringList({ "png", "jpg", "jpeg", "gif", "webp", "bmp", "svg" }).contains(suffix);
    if (isImage) {
        out.insert("kind", "image");
        out.insert("url", QUrl::fromLocalFile(fi.absoluteFilePath()).toString());
        return out;
    }
    if (suffix == QLatin1String("pdf")) {
        out.insert("kind", "pdf");
        return out;
    }
    // Text-like preview is capped: read at most 512 KiB (+1 byte to detect truncation) and
    // classify binary content from the first chunk, so huge binaries never load fully.
    const qint64 limit = 512 * 1024;
    QFile f(localPath);
    if (!f.open(QIODevice::ReadOnly)) {
        out.insert("kind", "missing");
        out.insert("text", QString());
        return out;
    }
    const QByteArray bytes = f.read(limit + 1);
    const bool truncated = bytes.size() > limit || size > limit;
    out.insert("truncated", truncated);
    const QByteArray head = bytes.left(int(qMin<qint64>(bytes.size(), limit)));
    if (head.contains('\0')) {
        out.insert("kind", "binary");
        return out;
    }
    const QString text = QString::fromUtf8(head);
    const bool isMarkdown = suffix == QLatin1String("md") || suffix == QLatin1String("markdown");
    if (isMarkdown) {
        out.insert("kind", "markdown");
        out.insert("text", text);
        out.insert("blocks", markdown ? markdown->blocks(text) : QVariantList());
    } else {
        out.insert("kind", "text");
        out.insert("text", text);
    }
    return out;
}

void ActionsSingleton::loadPreview(const QString &path, int ticket)
{
    const QVariantMap result = computePreview(path, m_markdown);
    QTimer::singleShot(0, this, [this, ticket, result]() { emit previewLoaded(ticket, result); });
}

} // namespace zabot
