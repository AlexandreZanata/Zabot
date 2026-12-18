#pragma once

#include <QObject>
#include <QColor>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantList>
#include <QVariantMap>
#include <QTimer>
#include <QUrl>

class QProcess;

namespace zabot {

// ---------------------------------------------------------------------------
// Ui (UiState): persisted key/value state in ui-state.json + navigation signal.
// ---------------------------------------------------------------------------
class UiState : public QObject
{
    Q_OBJECT
public:
    explicit UiState(QObject *parent = nullptr);
    Q_INVOKABLE QVariant value(const QString &key, const QVariant &fallback = QVariant()) const;
    Q_INVOKABLE void setValue(const QString &key, const QVariant &value);
    Q_INVOKABLE void navigate(const QString &area, const QString &section = QString());

signals:
    void navigateRequested(const QString &area, const QString &section);

private:
    void load();
    QJsonObject m_state;
    QString m_path;
};

// ---------------------------------------------------------------------------
// App (AppSingleton): appearance, palette, themes, language.
// ---------------------------------------------------------------------------
class AppSingleton : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
    Q_PROPERTY(QVariantList themes READ themes NOTIFY themesChanged)
    Q_PROPERTY(QString themesDir READ themesDir CONSTANT)
    Q_PROPERTY(QString contrast READ contrast WRITE setContrast NOTIFY changed)
    Q_PROPERTY(double textScale READ textScale WRITE setTextScale NOTIFY changed)
    Q_PROPERTY(QString motion READ motion WRITE setMotion NOTIFY changed)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    Q_PROPERTY(bool highContrast READ highContrast NOTIFY changed)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY changed)
    Q_PROPERTY(QVariantMap palette READ palette NOTIFY changed)
    Q_PROPERTY(QVariantList chatColors READ chatColors NOTIFY changed)
    Q_PROPERTY(bool webEngine READ webEngine CONSTANT)
    Q_PROPERTY(bool pdfViewer READ pdfViewer CONSTANT)
    Q_PROPERTY(bool firstRun READ firstRun NOTIFY changed)
    Q_PROPERTY(QString browserDataDir READ browserDataDir CONSTANT)
public:
    explicit AppSingleton(QObject *parent = nullptr);

    QString theme() const { return m_theme; }
    void setTheme(const QString &v);
    QVariantList themes() const { return m_themes; }
    QString themesDir() const;
    QString contrast() const { return m_contrast; }
    void setContrast(const QString &v);
    double textScale() const { return m_textScale; }
    void setTextScale(double v);
    QString motion() const { return m_motion; }
    void setMotion(const QString &v);
    QString language() const { return m_language; }
    void setLanguage(const QString &v);
    QVariantList languages() const { return { QStringLiteral("system"), QStringLiteral("pt_BR"), QStringLiteral("en") }; }
    bool light() const { return m_light; }
    bool highContrast() const { return m_contrast == QLatin1String("high"); }
    bool reducedMotion() const;
    QVariantMap palette() const { return m_palette; }
    QVariantList chatColors() const { return m_chatColors; }
    bool webEngine() const { return true; }
    bool pdfViewer() const { return true; }
    bool firstRun() const;
    QString browserDataDir() const;

    void adoptUiState(UiState *ui) { m_ui = ui; }
    Q_INVOKABLE void setOnboarded();
    Q_INVOKABLE void openThemesFolder();
    Q_INVOKABLE void reloadThemes();

signals:
    void changed();
    void themesChanged();
    void paletteChanged();
    void firstRunChanged();

private:
    void loadPrefs();
    void savePrefs();
    void reloadAll();
    QJsonObject builtinTheme(bool lightTheme) const;
    struct LoadedTheme {
        QString id;
        QString name;
        bool builtin = false;
        bool light = false;
        bool usable = true;
        QJsonObject colors;
        QJsonObject highContrast;
        QJsonArray chatColors;
        QStringList warnings;
    };
    LoadedTheme resolveTheme(const QJsonObject &file, const QString &id, bool builtin) const;
    void applyPalette();

    QString m_prefsPath;
    QString m_theme = QStringLiteral("system");
    QString m_contrast = QStringLiteral("normal");
    double m_textScale = 1.0;
    QString m_motion = QStringLiteral("system");
    QString m_language = QStringLiteral("system");
    bool m_onboarded = false;
    UiState *m_ui = nullptr;
    bool m_light = true;
    QVariantMap m_palette;
    QVariantList m_chatColors;
    QVariantList m_themes;
    QList<LoadedTheme> m_loaded;
};

// ---------------------------------------------------------------------------
// Background: keep running in background / autostart.
// ---------------------------------------------------------------------------
class BackgroundSingleton : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool keepRunning READ keepRunning WRITE setKeepRunning NOTIFY changed)
    Q_PROPERTY(bool autostartSupported READ autostartSupported CONSTANT)
    Q_PROPERTY(bool autostart READ autostart WRITE setAutostart NOTIFY changed)
public:
    explicit BackgroundSingleton(QObject *parent = nullptr);
    bool keepRunning() const { return m_keep; }
    void setKeepRunning(bool v);
    bool autostartSupported() const { return true; }
    bool autostart() const { return m_autostart; }
    void setAutostart(bool v);
    Q_INVOKABLE void quit();
signals:
    void changed();
    void failed(const QString &message);
private:
    bool m_keep = false;
    bool m_autostart = false;
};

// ---------------------------------------------------------------------------
// Updates: local update state machine (parity with the desktop's API).
// ---------------------------------------------------------------------------
class UpdatesViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed)
    Q_PROPERTY(QString rolledBack READ rolledBack NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString requirement READ requirement NOTIFY changed)
    Q_PROPERTY(bool bannerDismissed READ bannerDismissed NOTIFY changed)
    Q_PROPERTY(bool restartWhenIdle READ restartWhenIdle NOTIFY changed)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(int busy READ busy NOTIFY changed)
    Q_PROPERTY(QString current READ current CONSTANT)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(QString checkedText READ checkedText NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)
    Q_PROPERTY(QString notesUrl READ notesUrl NOTIFY changed)
    Q_PROPERTY(bool autoDownload READ autoDownload WRITE setAutoDownload NOTIFY changed)
    Q_PROPERTY(QString channel READ channel WRITE setChannel NOTIFY changed)
public:
    explicit UpdatesViewModel(QObject *parent = nullptr, QObject *busySource = nullptr);
    QString phase() const { return m_phase; }
    bool canApply() const { return m_canApply; }
    QString rolledBack() const { return m_rolledBack; }
    bool available() const { return m_available; }
    QString requirement() const { return QStringLiteral("none"); }
    bool bannerDismissed() const { return m_bannerDismissed; }
    bool restartWhenIdle() const { return m_restartWhenIdle; }
    QString latest() const { return m_latest; }
    int busy() const;
    QString current() const { return QStringLiteral("0.6.4"); }
    QString detail() const { return m_detail; }
    QString checkedText() const { return m_checkedText; }
    double progress() const { return m_progress; }
    QString progressText() const { return m_progressText; }
    QString notes() const { return m_notes; }
    QString notesUrl() const { return QString(); }
    bool autoDownload() const { return m_autoDownload; }
    void setAutoDownload(bool v);
    QString channel() const { return m_channel; }
    void setChannel(const QString &v);
    Q_INVOKABLE void restart(bool force);
    Q_INVOKABLE void dismissBanner();
    Q_INVOKABLE void download();
    Q_INVOKABLE void check();
    Q_INVOKABLE void cancelRestart();
    Q_INVOKABLE void openNotes();
signals:
    void changed();
    void failed(const QString &message);
private:
    void restartNow();
    QObject *m_busySource = nullptr;
    QTimer *m_restartTimer = nullptr;
    QProcess *m_upgradeProc = nullptr;
    QString m_phase = QStringLiteral("idle");
    QString m_latest = QStringLiteral("0.6.4");
    QString m_detail = QString();
    QString m_checkedText = QString();
    QString m_notes = QString();
    QString m_rolledBack = QString();
    QString m_progressText = QString();
    QString m_candidate = QString();
    bool m_bannerDismissed = false;
    bool m_available = false;
    bool m_canApply = false;
    bool m_restartWhenIdle = false;
    bool m_autoDownload = true;
    double m_progress = 0.0;
    QString m_channel = QStringLiteral("stable");
};

// ---------------------------------------------------------------------------
// Attention (AttentionSingleton): per-bot attention level.
// ---------------------------------------------------------------------------
class AttentionSingleton : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool windowFocused READ windowFocused WRITE setWindowFocused NOTIFY changed)
    Q_PROPERTY(bool windowShown READ windowShown WRITE setWindowShown NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit AttentionSingleton(QObject *parent = nullptr);
    bool windowFocused() const { return m_focused; }
    void setWindowFocused(bool v) { m_focused = v; emit changed(); }
    bool windowShown() const { return m_shown; }
    void setWindowShown(bool v) { m_shown = v; emit changed(); }
    int revision() const { return m_revision; }
    bool available() const { return true; }
    Q_INVOKABLE QString level(const QString &botId) const;
    Q_INVOKABLE void setLevel(const QString &botId, const QString &level);
signals:
    void changed();
    void revisionChanged();
    void notice(const QString &title, const QString &body, const QString &urgency);
    void failed(const QString &message);
private:
    bool m_focused = false;
    bool m_shown = false;
    int m_revision = 0;
    QVariantMap m_levels;
};

// ---------------------------------------------------------------------------
// AgentFolders: extra folders the agents may access.
// ---------------------------------------------------------------------------
class AgentFoldersViewModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
public:
    explicit AgentFoldersViewModel(QObject *parent = nullptr);
    int revision() const { return m_revision; }
    bool available() const { return true; }
    QVariantList entries() const;
    Q_INVOKABLE QString deniedFolder(const QString &text) const;
    Q_INVOKABLE bool add(const QString &path);
    Q_INVOKABLE void reload();
    Q_INVOKABLE void remove(const QString &path);
signals:
    void changed();
    void failed(const QString &message);
private:
    int m_revision = 0;
    QStringList m_folders;
    void load();
    void save();
};

// ---------------------------------------------------------------------------
// Actions (ActionsSingleton): filesystem and clipboard helpers.
// ---------------------------------------------------------------------------
class MarkdownSupport;

class ActionsSingleton : public QObject
{
    Q_OBJECT
public:
    explicit ActionsSingleton(QObject *parent = nullptr);
    void setMarkdown(MarkdownSupport *markdown) { m_markdown = markdown; }
    Q_INVOKABLE QString relativePath(const QString &base, const QString &path) const;
    Q_INVOKABLE void openFolder(const QString &path);
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void reveal(const QString &path);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void askOpen(const QString &address);
    Q_INVOKABLE void openWeb(const QString &address);
    Q_INVOKABLE void openTerminal(const QString &path);
    Q_INVOKABLE QString webAddress(const QString &text) const;
    Q_INVOKABLE void loadPreview(const QString &path, int ticket = 0);
signals:
    void linkRequested(const QString &address, const QString &host);
    void notice(const QString &message);
    void previewLoaded(int number, const QVariantMap &data);
private:
    MarkdownSupport *m_markdown = nullptr;
};

} // namespace zabot
