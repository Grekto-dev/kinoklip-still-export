// SPDX-License-Identifier: GPL-3.0-or-later
// kkstillexport: puts "Current Frame as Still..." into Kinoklip's File > Export menu.
//
// This is an ordinary Qt "generic" plugin (QT_QPA_GENERIC_PLUGINS), built with public Qt API only.
// It calls no Kinoklip C++ code: it finds the menus by their object names, and the picture comes
// from the script plugin local.still-export, which uses Kinoklip's public command layer. What it
// cannot recognise it leaves alone, so the worst case after an update is a missing menu entry.
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGenericPlugin>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>
#include <memory>

namespace kstill { // named: moc skips classes of an unnamed namespace

constexpr char kVersion[] = "1.0.0";
constexpr char kActionName[] = "local.still_export";
constexpr char kTitle[] = "Current Frame as Still…";
constexpr int kFindWindowMs = 500; ///< how often the main window is looked for until it exists
constexpr int kGiveUpMs = 20000; ///< a window without the menus we know after this: tell the user
constexpr int kStartLimitMs = 10000; ///< the script must report in within this time
constexpr int kRenderLimitMs = 180000; ///< and finish the frame within this one

/// Own folder in the application's data folder. Kinoklip's settings are never written.
QString dataDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/kinoklip-still-export");
    QDir().mkpath(dir);
    return dir;
}

QString plain(QString text)
{
    return text.remove(QLatin1Char('&')).section(QLatin1Char('\t'), 0, 0).trimmed();
}

/// The command id of a menu entry: its object name or, for the renamed entries of the Streamlined
/// menu layout, the id of the command they stand for.
QString commandId(const QAction* action)
{
    return action->objectName().isEmpty() ? action->property("kkMirrorOf").toString()
                                          : action->objectName();
}

// ---- The save window -------------------------------------------------------------------------

struct Format
{
    const char* label;
    const char* suffix;
    const char* writer; ///< QImageWriter format
};
constexpr Format kFormats[] = {
    {"PNG (lossless)", "png", "png"},
    {"TIFF (lossless)", "tif", "tiff"},
    {"JPEG", "jpg", "jpeg"},
};

class StillDialog : public QDialog
{
    Q_OBJECT
public:
    StillDialog(QWidget* parent, const QJsonObject& still, QSettings& settings,
        std::function<QString(const QKeySequence&)> conflict)
        : QDialog(parent)
        , m_source(still.value(QStringLiteral("file")).toString())
        , m_settings(settings)
        , m_conflict(std::move(conflict))
    {
        setObjectName(QStringLiteral("StillExportDialog"));
        setWindowTitle(QStringLiteral("Export Current Frame as Still"));
        QImageReader reader(m_source);
        reader.setAllocationLimit(0); // an 8K+ timeline is over Qt's default limit
        m_image = reader.read();

        auto* preview = new QLabel;
        preview->setAlignment(Qt::AlignCenter);
        preview->setObjectName(QStringLiteral("StillPreview"));
        if (!m_image.isNull()) {
            const QImage small = m_image.scaled(480, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            preview->setPixmap(QPixmap::fromImage(onBlack(small)));
        }
        auto* facts = new QLabel(QStringLiteral("%1 × %2  ·  %3  ·  frame %4")
                                     .arg(m_image.width())
                                     .arg(m_image.height())
                                     .arg(still.value(QStringLiteral("timecode")).toString())
                                     .arg(still.value(QStringLiteral("frame")).toInteger()));
        facts->setAlignment(Qt::AlignCenter);
        facts->setObjectName(QStringLiteral("StillFacts"));

        m_name = new QLineEdit(defaultName(still));
        m_name->setObjectName(QStringLiteral("StillName"));
        m_format = new QComboBox;
        m_format->setObjectName(QStringLiteral("StillFormat"));
        const QList<QByteArray> writers = QImageWriter::supportedImageFormats();
        for (const Format& f : kFormats) {
            if (writers.contains(QByteArray(f.writer)))
                m_format->addItem(QString::fromUtf8(f.label), QString::fromLatin1(f.suffix));
        }
        const int last = m_format->findData(settings.value(QStringLiteral("format"), QStringLiteral("png")));
        m_format->setCurrentIndex(std::max(0, last));
        m_quality = new QSpinBox;
        m_quality->setObjectName(QStringLiteral("StillQuality"));
        m_quality->setRange(1, 100);
        m_quality->setPrefix(QStringLiteral("Quality "));
        m_quality->setValue(settings.value(QStringLiteral("jpegQuality"), 95).toInt());
        auto* formatRow = new QHBoxLayout;
        formatRow->addWidget(m_format, 1);
        formatRow->addWidget(m_quality);

        m_dir = new QLineEdit(startDir(still));
        m_dir->setObjectName(QStringLiteral("StillFolder"));
        auto* browse = new QToolButton;
        browse->setText(QStringLiteral("Browse…"));
        auto* dirRow = new QHBoxLayout;
        dirRow->addWidget(m_dir, 1);
        dirRow->addWidget(browse);

        m_alpha = new QCheckBox(QStringLiteral("Keep transparency (off: black, as in the viewer)"));
        m_alpha->setObjectName(QStringLiteral("StillAlpha"));
        m_transparent = hasTransparency(m_image);
        m_alpha->setChecked(settings.value(QStringLiteral("keepTransparency"), false).toBool());

        m_shortcut = new QKeySequenceEdit(
            QKeySequence(settings.value(QStringLiteral("shortcut")).toString(), QKeySequence::PortableText));
        m_shortcut->setObjectName(QStringLiteral("StillShortcut"));
        auto* clear = new QToolButton;
        clear->setText(QStringLiteral("Clear"));
        connect(clear, &QToolButton::clicked, m_shortcut, &QKeySequenceEdit::clear);
        auto* keyRow = new QHBoxLayout;
        keyRow->addWidget(m_shortcut, 1);
        keyRow->addWidget(clear);
        m_keyNote = new QLabel;
        m_keyNote->setObjectName(QStringLiteral("StillShortcutNote"));
        m_keyNote->setWordWrap(true);
        m_keyNote->hide();

        auto* form = new QFormLayout;
        form->addRow(QStringLiteral("File name:"), m_name);
        form->addRow(QStringLiteral("Format:"), formatRow);
        form->addRow(QStringLiteral("Folder:"), dirRow);
        if (m_transparent)
            form->addRow(QString(), m_alpha);
        else
            m_alpha->setParent(this), m_alpha->hide();
        form->addRow(QStringLiteral("Shortcut:"), keyRow);
        form->addRow(QString(), m_keyNote);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        m_export = buttons->addButton(QStringLiteral("Export"), QDialogButtonBox::AcceptRole);
        m_export->setObjectName(QStringLiteral("StillExportButton"));

        auto* layout = new QVBoxLayout(this);
        layout->addWidget(preview, 1);
        layout->addWidget(facts);
        layout->addLayout(form);
        layout->addWidget(buttons);
        // Only now is the button in a dialog; Enter would press Cancel otherwise.
        buttons->button(QDialogButtonBox::Cancel)->setAutoDefault(false);
        m_export->setDefault(true);

        connect(m_format, &QComboBox::currentIndexChanged, this, [this] { formatChanged(); });
        connect(browse, &QToolButton::clicked, this, [this] {
            const QString dir = QFileDialog::getExistingDirectory(
                this, QStringLiteral("Folder for the Still"), m_dir->text());
            if (!dir.isEmpty())
                m_dir->setText(dir);
        });
        connect(m_shortcut, &QKeySequenceEdit::keySequenceChanged, this, [this] { checkShortcut(); });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, &StillDialog::exportStill);
        formatChanged();
        checkShortcut();
        m_name->setFocus();
        m_name->selectAll();
    }

    [[nodiscard]] QString written() const { return m_written; }

    /// The shortcut is a preference of its own: it is kept on Cancel too.
    void done(int result) override
    {
        const QKeySequence key = m_shortcut->keySequence();
        if (m_conflict(key).isEmpty())
            m_settings.setValue(QStringLiteral("shortcut"), key.toString(QKeySequence::PortableText));
        QDialog::done(result);
    }

private:
    static bool hasTransparency(const QImage& image)
    {
        if (!image.hasAlphaChannel())
            return false;
        const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < argb.height(); ++y) {
            const QRgb* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
            for (int x = 0; x < argb.width(); ++x) {
                if (qAlpha(line[x]) != 255)
                    return true;
            }
        }
        return false;
    }

    /// @p image over black: what the viewer and a video export show for transparent places.
    static QImage onBlack(const QImage& image)
    {
        QImage out(image.size(), QImage::Format_RGB32);
        out.fill(Qt::black);
        QPainter painter(&out);
        painter.drawImage(0, 0, image);
        return out;
    }

    static QString defaultName(const QJsonObject& still)
    {
        static const QRegularExpression bad(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1f]+"));
        static const QRegularExpression notDigit(QStringLiteral("[^0-9]+"));
        QString stem = still.value(QStringLiteral("timeline")).toString();
        if (stem.isEmpty())
            stem = still.value(QStringLiteral("project_name")).toString();
        stem = stem.replace(bad, QStringLiteral("_")).trimmed();
        if (stem.isEmpty())
            stem = QStringLiteral("Still");
        QString time = still.value(QStringLiteral("timecode")).toString();
        return stem + QLatin1Char('_') + time.replace(notDigit, QStringLiteral("-"));
    }

    QString startDir(const QJsonObject& still) const
    {
        const QString last = m_settings.value(QStringLiteral("folder")).toString();
        if (!last.isEmpty() && QFileInfo(last).isDir())
            return last;
        const QString project = still.value(QStringLiteral("project")).toString();
        if (!project.isEmpty())
            return QFileInfo(project).absolutePath();
        const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        return QFileInfo(pictures).isDir() ? pictures : QDir::homePath();
    }

    void formatChanged()
    {
        const bool jpeg = m_format->currentData() == QLatin1String("jpg");
        m_quality->setVisible(jpeg);
        m_alpha->setEnabled(!jpeg);
    }

    void checkShortcut()
    {
        const QString other = m_conflict(m_shortcut->keySequence());
        m_keyNote->setVisible(!other.isEmpty());
        m_keyNote->setText(QStringLiteral("Already used by “%1”: it will not be saved.").arg(other));
    }

    /// The full path for the name and format in the fields: a suffix of the chosen format is not
    /// doubled, everything else in the name (dots included) is kept.
    QString targetPath() const
    {
        QString name = m_name->text().trimmed();
        const QString suffix = m_format->currentData().toString();
        const QStringList same = suffix == QLatin1String("jpg")
            ? QStringList {QStringLiteral("jpg"), QStringLiteral("jpeg")}
            : suffix == QLatin1String("tif") ? QStringList {QStringLiteral("tif"), QStringLiteral("tiff")}
                                             : QStringList {suffix};
        if (!same.contains(QFileInfo(name).suffix().toLower()))
            name += QLatin1Char('.') + suffix;
        return QDir(m_dir->text().trimmed()).filePath(name);
    }

    void exportStill()
    {
        const auto refuse = [this](const QString& message) {
            QMessageBox::warning(this, windowTitle(), message);
        };
        const QString name = m_name->text().trimmed();
        if (name.isEmpty() || name.contains(QLatin1Char('/')))
            return refuse(QStringLiteral("Type a file name without “/”."));
        const QString dir = m_dir->text().trimmed();
        if (!QDir::isAbsolutePath(dir) || !QFileInfo(dir).isDir())
            return refuse(QStringLiteral("The folder does not exist:\n%1").arg(dir));
        if (m_image.isNull())
            return refuse(QStringLiteral("The rendered frame cannot be read."));
        const QString path = targetPath();
        if (QFileInfo::exists(path)
            && QMessageBox::question(this, windowTitle(),
                   QStringLiteral("%1 exists already. Replace it?").arg(QFileInfo(path).fileName()))
                != QMessageBox::Yes)
            return;
        QString error;
        if (!write(path, &error))
            return refuse(QStringLiteral("The still could not be saved:\n%1\n\n%2").arg(path, error));
        m_written = path;
        m_settings.setValue(QStringLiteral("folder"), dir);
        m_settings.setValue(QStringLiteral("format"), m_format->currentData());
        m_settings.setValue(QStringLiteral("jpegQuality"), m_quality->value());
        if (m_transparent)
            m_settings.setValue(QStringLiteral("keepTransparency"), m_alpha->isChecked());
        accept();
    }

    /// QSaveFile: an existing file is replaced only by a complete new one.
    bool write(const QString& path, QString* error)
    {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            *error = file.errorString();
            return false;
        }
        const QString suffix = m_format->currentData().toString();
        const bool keep = m_transparent && m_alpha->isChecked() && suffix != QLatin1String("jpg");
        if (suffix == QLatin1String("png") && (keep || !m_transparent)) {
            // Kinoklip's own file, byte for byte: nothing is encoded again.
            QFile source(m_source);
            if (!source.open(QIODevice::ReadOnly) || file.write(source.readAll()) != source.size()) {
                *error = source.errorString();
                return false;
            }
        } else {
            QImageWriter writer(&file, suffix == QLatin1String("jpg") ? "jpeg"
                    : suffix == QLatin1String("tif")                  ? "tiff"
                                                                      : "png");
            if (suffix == QLatin1String("jpg"))
                writer.setQuality(m_quality->value());
            else if (suffix == QLatin1String("tif"))
                writer.setCompression(1); // LZW
            if (!writer.write(keep ? m_image : onBlack(m_image))) {
                *error = writer.errorString();
                return false;
            }
        }
        if (!file.commit()) {
            *error = file.errorString();
            return false;
        }
        return true;
    }

    QString m_source;
    QSettings& m_settings;
    std::function<QString(const QKeySequence&)> m_conflict;
    QImage m_image;
    bool m_transparent = false;
    QString m_written;
    QLineEdit* m_name = nullptr;
    QComboBox* m_format = nullptr;
    QSpinBox* m_quality = nullptr;
    QLineEdit* m_dir = nullptr;
    QCheckBox* m_alpha = nullptr;
    QKeySequenceEdit* m_shortcut = nullptr;
    QLabel* m_keyNote = nullptr;
    QPushButton* m_export = nullptr;
};

// ---- The menu entry --------------------------------------------------------------------------

class StillExport : public QObject
{
    Q_OBJECT
public:
    StillExport()
        : m_settings(dataDir() + QStringLiteral("/settings.ini"), QSettings::IniFormat)
    {
        // Created while QApplication is still being constructed: do nothing before the event loop.
        QMetaObject::invokeMethod(this, &StillExport::start, Qt::QueuedConnection);
    }

    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Polish && object->objectName() == QLatin1String("ScriptOutput")) {
            // Only installed while our own script starts: its output window stays off the screen.
            static_cast<QWidget*>(object)->setAttribute(Qt::WA_DontShowOnScreen);
        } else if (object == m_bar
            && (event->type() == QEvent::ActionAdded || event->type() == QEvent::ActionRemoved)) {
            attachSoon(); // the menus are rebuilt when the menu layout changes
        } else if (object == m_window && event->type() == QEvent::WindowActivate) {
            applyShortcut(); // keys may have been changed in Preferences
        }
        return QObject::eventFilter(object, event);
    }

private:
    void start()
    {
        if (!qobject_cast<QApplication*>(QCoreApplication::instance())
            || QGuiApplication::platformName() == QLatin1String("offscreen"))
            return; // the command line
        m_guard = dataDir() + QStringLiteral("/attaching");
        QFile guard(m_guard);
        if (guard.open(QIODevice::ReadOnly)
            && QString::fromUtf8(guard.readAll()) == QCoreApplication::applicationVersion()) {
            report("disabled", QStringLiteral("Kinoklip ended while the menu entry was being added; "
                                              "run kk-still reset to try again"));
            return;
        }
        guard.close();
        m_find.setInterval(kFindWindowMs);
        connect(&m_find, &QTimer::timeout, this, &StillExport::findWindow);
        m_find.start();
    }

    void findWindow()
    {
        QMainWindow* window = nullptr;
        QMenuBar* bar = nullptr;
        for (QWidget* w : QApplication::topLevelWidgets()) {
            auto* candidate = qobject_cast<QMainWindow*>(w);
            if (!candidate || !candidate->isVisible())
                continue;
            window = candidate;
            bar = candidate->findChild<QMenuBar*>();
            if (bar && exportMenu(bar))
                break;
        }
        if (!window)
            return;
        if (!bar || !exportMenu(bar)) {
            if (!m_waiting.isValid())
                m_waiting.start();
            if (m_waiting.elapsed() > kGiveUpMs) {
                m_find.stop();
                m_window = window;
                report("no_menu", QStringLiteral("File > Export was not recognised"));
                noticeOnce(window, QStringLiteral("no_menu"),
                    QStringLiteral("This Kinoklip version has other menus, so “%1” could not be added "
                                   "to File > Export.\n\nIt is still in the Scripts menu.")
                        .arg(QString::fromUtf8(kTitle)));
            }
            return;
        }
        m_find.stop();
        m_window = window;
        m_bar = bar;
        window->installEventFilter(this);
        bar->installEventFilter(this);
        connect(window, &QObject::destroyed, &m_find, qOverload<>(&QTimer::start));

        QFile guard(m_guard);
        if (guard.open(QIODevice::WriteOnly))
            guard.write(QCoreApplication::applicationVersion().toUtf8());
        guard.close();
        attach();
        QFile::remove(m_guard);
    }

    /// The Export submenu: the menu with several "file.export_..." commands (their ids are stable
    /// names that keyboard profiles refer to), in either menu layout and any language. Only menus
    /// that hang on the bar count: replaced ones live on for a moment.
    static QMenu* exportMenu(const QWidget* barOrMenu)
    {
        int exports = 0;
        for (const QAction* a : barOrMenu->actions()) {
            exports += commandId(a).startsWith(QLatin1String("file.export_"));
            if (a->menu()) {
                if (QMenu* found = exportMenu(a->menu()))
                    return found;
            }
        }
        return exports >= 2 ? qobject_cast<QMenu*>(const_cast<QWidget*>(barOrMenu)) : nullptr;
    }

    /// Kinoklip's own command for this, should it get one: an entry of the Export menu, or any
    /// "file." command, that speaks of a still or of exporting a frame.
    QString nativeEntry(const QMenu* menu) const
    {
        static const QRegularExpression id(
            QStringLiteral("still|(export|save|grab).*(frame|image|picture)|frame.*(export|save|image|png)"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression text(
            QStringLiteral("\\bstill\\b|\\bframe\\b"), QRegularExpression::CaseInsensitiveOption);
        QList<QAction*> all = m_window->actions();
        all += menu->actions();
        for (const QAction* a : all) {
            if (a == m_action || a->isSeparator())
                continue;
            const QString command = commandId(a);
            if (command.startsWith(QLatin1String("file.")) && command.contains(id))
                return command;
            if (menu->actions().contains(a) && plain(a->text()).contains(text))
                return plain(a->text());
        }
        return {};
    }

    void attachSoon()
    {
        if (m_attachQueued)
            return;
        m_attachQueued = true;
        QTimer::singleShot(0, this, [this] {
            m_attachQueued = false;
            attach();
        });
    }

    void attach()
    {
        QMenu* menu = m_window && m_bar ? exportMenu(m_bar) : nullptr;
        if (!menu)
            return;
        const QString native = nativeEntry(menu);
        if (!native.isEmpty()) {
            delete m_action;
            report("native", native);
            noticeOnce(m_window, QStringLiteral("native"),
                QStringLiteral("Kinoklip now has its own command for this (“%1”), so the custom “%2” "
                               "was not added.\n\nTo remove the customisation: kk-still uninstall")
                    .arg(native, QString::fromUtf8(kTitle)));
            return;
        }
        if (!m_action) {
            m_action = new QAction(QString::fromUtf8(kTitle), m_window);
            m_action->setObjectName(QLatin1String(kActionName));
            const QString tip = QStringLiteral(
                "Saves the frame at the playhead as a picture, at timeline resolution");
            m_action->setToolTip(tip);
            m_action->setStatusTip(tip);
            connect(m_action, &QAction::triggered, this, &StillExport::begin);
            m_window->addAction(m_action); // the shortcut works in the whole window
        }
        if (!menu->actions().contains(m_action)) {
            const QList<QAction*> entries = menu->actions();
            QAction* before = entries.value(0); // after Quick Export when it is there, else first
            for (int i = 0; i + 1 < entries.size(); ++i) {
                if (commandId(entries[i]) == QLatin1String("file.quick_export"))
                    before = entries[i + 1];
            }
            menu->insertAction(before, m_action);
        }
        applyShortcut();
        report("attached", plain(menu->title()));
    }

    // ---- Shortcut ----

    /// The text of another command of the window that has key @p key, or empty.
    QString conflict(const QKeySequence& key) const
    {
        if (key.isEmpty() || !m_window)
            return {};
        QList<QAction*> all = m_window->actions();
        all += m_window->findChildren<QAction*>();
        for (const QAction* a : std::as_const(all)) {
            if (a != m_action && a->shortcuts().contains(key))
                return plain(a->text());
        }
        for (const QShortcut* s : m_window->findChildren<QShortcut*>()) {
            if (s->key() == key)
                return s->objectName().isEmpty() ? QStringLiteral("another command") : s->objectName();
        }
        return {};
    }

    /// Two commands with one key would both stop working, so Kinoklip's own command wins.
    void applyShortcut()
    {
        if (!m_action)
            return;
        const QKeySequence key(
            m_settings.value(QStringLiteral("shortcut")).toString(), QKeySequence::PortableText);
        const QString other = conflict(key);
        const QKeySequence use = other.isEmpty() ? key : QKeySequence();
        if (m_action->shortcut() != use) {
            m_action->setShortcut(use);
            if (!other.isEmpty())
                log(QStringLiteral("shortcut %1 is off: used by %2").arg(key.toString(), other));
        }
    }

    // ---- One export ----

    QAction* scriptAction() const
    {
        const auto menus = m_window->findChildren<QMenu*>(QStringLiteral("menu:settings.scripts"));
        for (const QMenu* menu : menus) {
            for (QAction* a : menu->actions()) {
                if (plain(a->text()) == QString::fromUtf8(kTitle))
                    return a;
            }
        }
        return nullptr;
    }

    void begin()
    {
        if (m_job || !m_window)
            return;
        QAction* script = scriptAction();
        if (!script) {
            QMessageBox::information(m_window, QStringLiteral("Current Frame as Still"),
                QStringLiteral("The plugin “Current Frame as Still” is switched off or missing.\n\n"
                               "Tick it in Workspace > Plugins… and try again."));
            return;
        }
        // Hold the picture: during playback the playhead would move on until the script asks.
        for (QAction* a : m_window->actions()) {
            if (a->objectName() == QLatin1String("transport.shuttle_stop"))
                a->trigger();
        }
        m_job = std::make_unique<QTemporaryDir>();
        if (!m_job->isValid())
            return fail(QStringLiteral("A temporary folder cannot be made: %1").arg(m_job->errorString()));

        if (auto* output = m_window->findChild<QDialog*>(QStringLiteral("ScriptOutput")))
            output->setAttribute(Qt::WA_DontShowOnScreen, !output->isVisible());
        qputenv("KSTILL_DIR", QFile::encodeName(m_job->path()));
        qApp->installEventFilter(this);
        script->trigger();
        qApp->removeEventFilter(this);
        qunsetenv("KSTILL_DIR");
        if (auto* output = m_window->findChild<QDialog*>(QStringLiteral("ScriptOutput"));
            output && output->testAttribute(Qt::WA_DontShowOnScreen)) {
            output->hide();
            output->setAttribute(Qt::WA_DontShowOnScreen, false);
        }
        QApplication::setOverrideCursor(Qt::BusyCursor);
        m_elapsed.start();
        poll();
    }

    void poll()
    {
        QFile file(m_job->filePath(QStringLiteral("result.json")));
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonObject still = QJsonDocument::fromJson(file.readAll()).object();
            QApplication::restoreOverrideCursor();
            if (still.value(QStringLiteral("ok")).toBool())
                return save(still);
            return fail(still.value(QStringLiteral("error")).toString());
        }
        const bool started = QFileInfo::exists(m_job->filePath(QStringLiteral("started")));
        if (m_elapsed.elapsed() > (started ? kRenderLimitMs : kStartLimitMs)) {
            QApplication::restoreOverrideCursor();
            const auto* text = m_window
                ? m_window->findChild<QPlainTextEdit*>(QStringLiteral("ScriptOutputText"))
                : nullptr;
            return fail(QStringLiteral("The frame was not rendered in time.\n\n%1")
                            .arg(text ? text->toPlainText().trimmed() : QString()));
        }
        QTimer::singleShot(30, this, &StillExport::poll);
    }

    void fail(const QString& message)
    {
        m_job.reset();
        log(QStringLiteral("export failed: ") + message);
        QMessageBox::warning(m_window, QStringLiteral("Current Frame as Still"), message);
    }

    void save(const QJsonObject& still)
    {
        StillDialog dialog(m_window, still, m_settings,
            [this](const QKeySequence& key) { return conflict(key); });
        dialog.exec();
        m_job.reset();
        if (!dialog.written().isEmpty())
            log(QStringLiteral("saved ") + dialog.written());
        applyShortcut();
    }

    // ---- Telling what happened ----

    void log(const QString& line)
    {
        QFile file(dataDir() + QStringLiteral("/still-export.log"));
        const bool fresh = file.size() > 200 * 1024;
        if (file.open(QIODevice::WriteOnly | (fresh ? QIODevice::Truncate : QIODevice::Append)))
            file.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QLatin1Char(' ') + line
                + QLatin1Char('\n')).toUtf8());
    }

    /// status.json, read by `kk-still status`.
    void report(const char* state, const QString& detail)
    {
        const QJsonObject status {{QStringLiteral("state"), QLatin1String(state)},
            {QStringLiteral("detail"), detail},
            {QStringLiteral("module"), QLatin1String(kVersion)},
            {QStringLiteral("kinoklip"), QCoreApplication::applicationVersion()},
            {QStringLiteral("qt"), QLatin1String(qVersion())},
            {QStringLiteral("scriptEnabled"), m_window && scriptAction() != nullptr},
            {QStringLiteral("time"), QDateTime::currentDateTime().toString(Qt::ISODate)}};
        QSaveFile file(dataDir() + QStringLiteral("/status.json"));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(status).toJson());
            file.commit();
        }
        log(QStringLiteral("%1 (%2), Kinoklip %3, Qt %4")
                .arg(QLatin1String(state), detail, QCoreApplication::applicationVersion(),
                    QLatin1String(qVersion())));
    }

    /// A message once per Kinoklip version, without blocking the window.
    void noticeOnce(QWidget* parent, const QString& kind, const QString& message)
    {
        const QString key = QStringLiteral("notice/") + kind;
        if (m_settings.value(key).toString() == QCoreApplication::applicationVersion())
            return;
        m_settings.setValue(key, QCoreApplication::applicationVersion());
        auto* box = new QMessageBox(QMessageBox::Information, QStringLiteral("Current Frame as Still"),
            message, QMessageBox::Ok, parent);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setModal(false);
        box->show();
    }

    QSettings m_settings;
    QString m_guard;
    QTimer m_find;
    QElapsedTimer m_waiting;
    QElapsedTimer m_elapsed;
    QPointer<QMainWindow> m_window;
    QPointer<QMenuBar> m_bar;
    QPointer<QAction> m_action;
    bool m_attachQueued = false;
    std::unique_ptr<QTemporaryDir> m_job;
};

class StillExportPlugin : public QGenericPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "stillexport.json")
public:
    QObject* create(const QString& key, const QString&) override
    {
        const bool ours = key.compare(QLatin1String("kkstillexport"), Qt::CaseInsensitive) == 0;
        // Only in Kinoklip itself, should another program inherit the environment.
        const QString program = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalFilePath();
        return ours && QFileInfo(program).fileName() == QLatin1String("kinoklip") ? new StillExport
                                                                                 : nullptr;
    }
};

} // namespace kstill

#include "stillexport.moc"
