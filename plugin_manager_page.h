#pragma once

#include "runtime_manager.h"

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QSplitter>
#include <QScrollArea>
#include <QListWidget>
#include <QListWidgetItem>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QRegularExpression>
#include <functional>

struct PluginInputSpec {
    QString key;          // مثال: --file أو --mode (أو فارغ لتمرير قيمة موضعية)
    QString label;        // التسمية الظاهرة في الواجهة
    QString type;         // text | file | dir | combo | checkbox
    QString defaultValue;
    QStringList options;  // عند type == combo
    bool required = false;
};

struct PluginPresetAction {
    QString label;        // عنوان الزر السريع
    QString args;         // وسائط سطر الأوامر الممررة عند الضغط
    QString style;        // action | secondary | danger
};

struct LabPluginInfo {
    QString id;
    QString name;
    QString category;
    QString runtime;        // python | powershell | cmd | java | exe
    QString entryPath;      // المسار الكامل لملف التشغيل
    QString pluginDir;      // مجلد العمل للإضافة
    QString risk;           // safe | moderate | critical
    bool aiEnabled = true;
    QString aiDescription;
    bool hasRequirements = false;
    bool depsInstalled = false;
    bool isFromManifest = false;

    // خصائص التبويب الديناميكي العلوي
    bool asTab = false;
    QString tabTitle;
    QString tabIcon;
    QString tabColor;
    QList<PluginPresetAction> presets;
    QList<PluginInputSpec> inputs;
};

// ============================================================================
// 1. سجل الإضافات الموحد (يُستخدم من الواجهة والوكيل الذكي والتبويبات الديناميكية)
// ============================================================================
class LabPluginRegistry {
public:
    static LabPluginRegistry& instance() {
        static LabPluginRegistry inst;
        return inst;
    }

    QString pluginsRootDir() const {
        return LabRuntimeManager::instance().pluginsDir();
    }

    // استخراج أي ملف .zip موضوع مباشرة في مجلد Plugins/ ونقله إلى Plugins/_archives/
    QStringList autoExtractPendingZips() {
        QStringList extractedLogs;
        QDir root(pluginsRootDir());
        QStringList zips = root.entryList(QStringList() << "*.zip", QDir::Files);
        if (zips.isEmpty()) return extractedLogs;

        QString archiveDir = root.absoluteFilePath("_archives");
        QDir().mkpath(archiveDir);

        for (const QString &zipName : zips) {
            QString zipFull = root.absoluteFilePath(zipName);
            QString baseName = QFileInfo(zipName).completeBaseName();
            QString destDir = root.absoluteFilePath(baseName);

            QString psCmd = QString("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                                .arg(QDir::toNativeSeparators(zipFull).replace("'", "''"),
                                     QDir::toNativeSeparators(destDir).replace("'", "''"));
            QProcess p;
            p.start("powershell", {"-NoProfile", "-Command", psCmd});
            if (p.waitForFinished(120000) && p.exitCode() == 0) {
                flattenSingleNestedFolder(destDir);
                QString archivedPath = archiveDir + "/" + zipName;
                if (QFile::exists(archivedPath)) QFile::remove(archivedPath);
                QFile::rename(zipFull, archivedPath);
                extractedLogs << ("✔ تم فك ضغط الإضافة تلقائياً: " + zipName + " ⬅ Plugins/" + baseName);
            } else {
                extractedLogs << ("✖ فشل فك ضغط: " + zipName);
            }
        }
        return extractedLogs;
    }

    // مسح شامل لمجلد Plugins/ (المجلدات المزودة بـ plugin.json + السكربتات الفردية)
    QList<LabPluginInfo> scanAllPlugins() {
        m_plugins.clear();
        QDir root(pluginsRootDir());

        // 1. فحص المجلدات الفرعية داخل Plugins/
        QStringList subDirs = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &dirName : subDirs) {
            if (dirName.startsWith('_') || dirName.startsWith('.')) continue;
            QString fullDir = root.absoluteFilePath(dirName);
            QString manifestPath = fullDir + "/plugin.json";

            if (QFile::exists(manifestPath)) {
                LabPluginInfo info;
                if (parseManifest(manifestPath, fullDir, info)) {
                    m_plugins.append(info);
                }
            } else {
                LabPluginInfo autoInfo;
                if (autoDetectFolderPlugin(fullDir, dirName, autoInfo)) {
                    m_plugins.append(autoInfo);
                }
            }
        }

        // 2. فحص السكربتات والملفات التنفيذية المفردة الموضوعة مباشرة في Plugins/
        QStringList filters = {"*.py", "*.ps1", "*.bat", "*.cmd", "*.exe", "*.jar"};
        QStringList files = root.entryList(filters, QDir::Files, QDir::Name);
        for (const QString &fileName : files) {
            QString fullPath = root.absoluteFilePath(fileName);
            QFileInfo fi(fullPath);
            LabPluginInfo info;
            info.id = sanitizeId(fi.completeBaseName());
            info.name = fi.completeBaseName() + " (" + fi.suffix().toUpper() + ")";
            info.category = "سكربت سريع";
            info.runtime = inferRuntimeFromExtension(fi.suffix());
            info.entryPath = fullPath;
            info.pluginDir = root.absolutePath();
            info.risk = "moderate";
            info.aiEnabled = true;
            info.aiDescription = "إضافة سكربت فردي (" + fileName + ") موضوعة في مجلد Plugins.";
            info.isFromManifest = false;
            info.tabTitle = fi.completeBaseName();
            info.tabIcon = defaultIconForRuntime(info.runtime);
            info.tabColor = "#0EA5E9";
            m_plugins.append(info);
        }

        return m_plugins;
    }

    const QList<LabPluginInfo>& cachedPlugins() const { return m_plugins; }

    // إرجاع الإضافات المفعّل لها خيار التبويب المستقل (as_tab: true) لدمجها في الشريط العلوي
    QList<LabPluginInfo> tabPlugins(bool rescan = true) {
        if (rescan) {
            autoExtractPendingZips();
            scanAllPlugins();
        }
        QList<LabPluginInfo> res;
        for (const auto &p : m_plugins) {
            if (p.asTab) res.append(p);
        }
        return res;
    }

    // تثبيت أو إلغاء تثبيت أي إضافة كتبويب مستقل وحفظ الإعداد تلقائياً في plugin.json
    bool setPluginAsTab(LabPluginInfo &info, bool enable) {
        QDir root(pluginsRootDir());
        QString targetDir = info.pluginDir;
        QString entryFileName = QFileInfo(info.entryPath).fileName();

        // إذا كانت إضافة سكربت فردي موضوعة مباشرة في Plugins/ نضعها في مجلدها الخاص لإنشاء plugin.json
        if (QDir(targetDir).canonicalPath() == root.canonicalPath()) {
            QString newDir = root.absoluteFilePath(info.id);
            QDir().mkpath(newDir);
            QString movedEntry = newDir + "/" + entryFileName;
            if (QFile::exists(movedEntry)) QFile::remove(movedEntry);
            if (!QFile::rename(info.entryPath, movedEntry)) {
                if (!QFile::copy(info.entryPath, movedEntry)) return false;
                QFile::remove(info.entryPath);
            }
            targetDir = newDir;
            info.pluginDir = newDir;
            info.entryPath = movedEntry;
        }

        QString manifestPath = targetDir + "/plugin.json";
        QJsonObject obj;
        if (QFile::exists(manifestPath)) {
            QFile rf(manifestPath);
            if (rf.open(QIODevice::ReadOnly)) {
                QJsonDocument doc = QJsonDocument::fromJson(rf.readAll());
                if (doc.isObject()) obj = doc.object();
                rf.close();
            }
        } else {
            obj["id"] = info.id;
            obj["name"] = info.name;
            obj["category"] = info.category;
            obj["runtime"] = info.runtime;
            obj["entry"] = QDir(targetDir).relativeFilePath(info.entryPath);
            obj["risk"] = info.risk;
            obj["ai_enabled"] = info.aiEnabled;
            obj["ai_description"] = info.aiDescription;
            obj["inputs"] = QJsonArray();
        }

        obj["as_tab"] = enable;
        if (!obj.contains("tab_title")) obj["tab_title"] = info.tabTitle.isEmpty() ? info.name : info.tabTitle;
        if (!obj.contains("tab_icon")) obj["tab_icon"] = info.tabIcon.isEmpty() ? defaultIconForRuntime(info.runtime) : info.tabIcon;
        if (!obj.contains("tab_color")) obj["tab_color"] = info.tabColor.isEmpty() ? "#0EA5E9" : info.tabColor;

        QFile wf(manifestPath);
        if (!wf.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) return false;
        wf.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        wf.close();

        info.asTab = enable;
        info.isFromManifest = true;
        return true;
    }

    bool findById(const QString &pluginId, LabPluginInfo &out) {
        if (m_plugins.isEmpty()) scanAllPlugins();
        for (const auto &p : m_plugins) {
            if (p.id.compare(pluginId.trimmed(), Qt::CaseInsensitive) == 0) {
                out = p;
                return true;
            }
        }
        return false;
    }

    // تجهيز أمر التشغيل الفعلي لأي إضافة حسب نوع بيئتها
    bool buildExecutionCommand(const LabPluginInfo &info, const QStringList &extraArgs,
                               QString &programOut, QStringList &argsOut) const {
        auto &rm = LabRuntimeManager::instance();
        QString rt = info.runtime.toLower().trimmed();

        if (rt == "python" || rt == "py") {
            rm.ensurePythonSiteReady();
            programOut = rm.pythonExe();
            argsOut = QStringList{"-u", info.entryPath};
            argsOut.append(extraArgs);
            return true;
        }
        if (rt == "powershell" || rt == "ps1") {
            programOut = "powershell";
            argsOut = QStringList{"-NoProfile", "-ExecutionPolicy", "Bypass", "-File", info.entryPath};
            argsOut.append(extraArgs);
            return true;
        }
        if (rt == "cmd" || rt == "bat") {
            programOut = "cmd.exe";
            argsOut = QStringList{"/c", info.entryPath};
            argsOut.append(extraArgs);
            return true;
        }
        if (rt == "java" || rt == "jar") {
            programOut = rm.javaExe();
            argsOut = QStringList{"-jar", info.entryPath};
            argsOut.append(extraArgs);
            return true;
        }
        if (rt == "exe" || rt == "native") {
            programOut = info.entryPath;
            argsOut = extraArgs;
            return true;
        }
        return false;
    }

    // نص جاهز للحقن داخل System Prompt الخاص بالوكيل الذكي ليتعرف على الإضافات الجديدة تلقائياً
    QString buildAiPluginsPromptBlock() {
        autoExtractPendingZips();
        scanAllPlugins();

        QStringList lines;
        for (const auto &p : m_plugins) {
            if (!p.aiEnabled) continue;
            QStringList inputHints;
            for (const auto &in : p.inputs) {
                QString k = in.key.isEmpty() ? "<arg>" : in.key;
                inputHints << QString("%1 (%2)").arg(k, in.type);
            }
            QString hintStr = inputHints.isEmpty() ? "بدون معاملات إلزامية" : inputHints.join(", ");
            lines << QString("- plugin_id='%1' | الاسم: %2 | الخطورة: %3 | المدخلات: [%4] | الوصف: %5")
                         .arg(p.id, p.name, p.risk, hintStr, p.aiDescription);
        }

        if (lines.isEmpty()) return QString();
        return "\n\n[الإضافات الديناميكية المثبتة حالياً في مجلد Plugins/ (يمكنك تشغيلها عبر أداة run_plugin)]:\n"
               + lines.join("\n");
    }

    // تشغيل متزامن للإضافة (يستدعيه الوكيل الذكي مباشرة)
    QString executePluginSync(const QString &pluginId, const QString &argsStr, int timeoutMs = 60000) {
        scanAllPlugins();
        LabPluginInfo info;
        if (!findById(pluginId, info)) {
            return "ERROR: Plugin not found in Plugins/: " + pluginId;
        }

        if (info.hasRequirements && !info.depsInstalled) {
            QString reqPath = info.pluginDir + "/requirements.txt";
            QProcess pip;
            pip.setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
            pip.start(LabRuntimeManager::instance().pythonExe(),
                      {"-m", "pip", "install", "--no-warn-script-location", "--prefer-binary", "-r", reqPath});
            if (pip.waitForFinished(120000) && pip.exitCode() == 0) {
                QFile mark(info.pluginDir + "/.deps_installed");
                if (mark.open(QIODevice::WriteOnly)) { mark.write("ok"); mark.close(); }
            }
        }

        QString prog;
        QStringList args;
        QStringList extra = argsStr.trimmed().isEmpty() ? QStringList() : QProcess::splitCommand(argsStr);
        if (!buildExecutionCommand(info, extra, prog, args)) {
            return "ERROR: Unsupported plugin runtime: " + info.runtime;
        }

        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
        if (QDir(info.pluginDir).exists()) p.setWorkingDirectory(info.pluginDir);
        p.start(prog, args);
        if (!p.waitForStarted(4000)) return "ERROR: Failed to start plugin process: " + prog;
        if (!p.waitForFinished(timeoutMs)) {
            p.kill();
            return "ERROR: Plugin timed out after " + QString::number(timeoutMs / 1000) + "s.\n" + QString::fromUtf8(p.readAll());
        }
        QString out = QString::fromUtf8(p.readAll()).trimmed();
        return out.isEmpty() ? QString("(ExitCode=%1, no output)").arg(p.exitCode()) : out;
    }

    static QString defaultIconForRuntime(const QString &rt) {
        if (rt == "python") return "🐍";
        if (rt == "powershell") return "💠";
        if (rt == "java") return "☕";
        if (rt == "exe") return "⚙️";
        return "🧩";
    }

private:
    LabPluginRegistry() = default;
    QList<LabPluginInfo> m_plugins;

    static QString sanitizeId(const QString &raw) {
        QString s = raw.trimmed().toLower();
        s.replace(' ', '_');
        return s;
    }

    static QString inferRuntimeFromExtension(const QString &extRaw) {
        QString ext = extRaw.toLower();
        if (ext == "py") return "python";
        if (ext == "ps1") return "powershell";
        if (ext == "bat" || ext == "cmd") return "cmd";
        if (ext == "jar") return "java";
        return "exe";
    }

    static void flattenSingleNestedFolder(const QString &dirPath) {
        QDir d(dirPath);
        QStringList files = d.entryList(QDir::Files);
        QStringList subDirs = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (files.isEmpty() && subDirs.size() == 1) {
            QString inner = d.absoluteFilePath(subDirs.first());
            QDir innerDir(inner);
            for (const QString &entry : innerDir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
                QFile::rename(innerDir.absoluteFilePath(entry), d.absoluteFilePath(entry));
            }
            d.rmdir(subDirs.first());
        }
    }

    bool parseManifest(const QString &manifestPath, const QString &dirPath, LabPluginInfo &info) const {
        QFile f(manifestPath);
        if (!f.open(QIODevice::ReadOnly)) return false;
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        if (!doc.isObject()) return false;

        QJsonObject o = doc.object();
        QString entryRel = o.value("entry").toString().trimmed();
        if (entryRel.isEmpty()) return false;

        QString entryFull = QDir(dirPath).absoluteFilePath(entryRel);
        if (!QFile::exists(entryFull)) return false;

        info.id = o.value("id").toString(sanitizeId(QFileInfo(dirPath).fileName()));
        info.name = o.value("name").toString(info.id);
        info.category = o.value("category").toString("إضافة مخصصة");
        info.runtime = o.value("runtime").toString(inferRuntimeFromExtension(QFileInfo(entryFull).suffix()));
        info.entryPath = entryFull;
        info.pluginDir = dirPath;
        info.risk = o.value("risk").toString("moderate").toLower();
        info.aiEnabled = o.value("ai_enabled").toBool(true);
        info.aiDescription = o.value("ai_description").toString("إضافة مخصصة من plugin.json.");
        info.hasRequirements = QFile::exists(dirPath + "/requirements.txt");
        info.depsInstalled = QFile::exists(dirPath + "/.deps_installed");
        info.isFromManifest = true;

        // قراءة خصائص التبويب الديناميكي العلوي
        info.asTab = o.value("as_tab").toBool(false);
        info.tabTitle = o.value("tab_title").toString(info.name);
        info.tabIcon = o.value("tab_icon").toString(defaultIconForRuntime(info.runtime));
        info.tabColor = o.value("tab_color").toString("#0EA5E9");

        for (const QJsonValue &pv : o.value("presets").toArray()) {
            QJsonObject po = pv.toObject();
            PluginPresetAction act;
            act.label = po.value("label").toString().trimmed();
            act.args = po.value("args").toString().trimmed();
            act.style = po.value("style").toString("secondary").toLower();
            if (!act.label.isEmpty()) info.presets.append(act);
        }

        for (const QJsonValue &iv : o.value("inputs").toArray()) {
            QJsonObject io = iv.toObject();
            PluginInputSpec spec;
            spec.key = io.value("key").toString().trimmed();
            spec.label = io.value("label").toString(spec.key.isEmpty() ? "مدخل" : spec.key);
            spec.type = io.value("type").toString("text").toLower();
            spec.defaultValue = io.value("default").toString();
            spec.required = io.value("required").toBool(false);
            for (const QJsonValue &ov : io.value("options").toArray()) {
                spec.options << ov.toString();
            }
            info.inputs.append(spec);
        }
        return true;
    }

    bool autoDetectFolderPlugin(const QString &dirPath, const QString &dirName, LabPluginInfo &info) const {
        QDir d(dirPath);
        QStringList preferred = {
            "main.py", "run.py", dirName + ".py",
            "main.ps1", "run.ps1", "run.bat", dirName + ".exe"
        };
        QString foundFile;
        for (const QString &cand : preferred) {
            if (QFile::exists(d.absoluteFilePath(cand))) {
                foundFile = d.absoluteFilePath(cand);
                break;
            }
        }
        if (foundFile.isEmpty()) {
            QStringList anyScripts = d.entryList({"*.py", "*.ps1", "*.bat", "*.exe", "*.jar"}, QDir::Files, QDir::Name);
            if (!anyScripts.isEmpty()) foundFile = d.absoluteFilePath(anyScripts.first());
        }
        if (foundFile.isEmpty()) return false;

        QFileInfo fi(foundFile);
        info.id = sanitizeId(dirName);
        info.name = dirName + " (" + fi.fileName() + ")";
        info.category = "مجلد إضافة";
        info.runtime = inferRuntimeFromExtension(fi.suffix());
        info.entryPath = foundFile;
        info.pluginDir = dirPath;
        info.risk = "moderate";
        info.aiEnabled = true;
        info.aiDescription = "إضافة مكتشفة تلقائياً داخل المجلد Plugins/" + dirName;
        info.hasRequirements = QFile::exists(dirPath + "/requirements.txt");
        info.depsInstalled = QFile::exists(dirPath + "/.deps_installed");
        info.isFromManifest = false;
        info.tabTitle = dirName;
        info.tabIcon = defaultIconForRuntime(info.runtime);
        info.tabColor = "#0EA5E9";
        return true;
    }
};

// ============================================================================
// 2. صفحة تشغيل إضافة مستقلة (تُستخدم كتبويب علوي ديناميكي وداخل مدير الإضافات)
// ============================================================================
class PluginRunnerWidget : public QWidget {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;
    using MissingModCallback = std::function<void(const QString&)>;

    explicit PluginRunnerWidget(LogCallback logger, bool standaloneCard = true, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)), m_standaloneCard(standaloneCard) {
        buildUi();
    }

    PluginRunnerWidget(const LabPluginInfo &info, LogCallback logger, bool standaloneCard = true, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)), m_standaloneCard(standaloneCard) {
        buildUi();
        setPlugin(info);
    }

    ~PluginRunnerWidget() override {
        stopActivePlugin();
    }

    void setOnMissingModuleCallback(MissingModCallback cb) {
        m_onMissingModule = std::move(cb);
    }

    bool isRunning() const {
        return m_activeProc && m_activeProc->state() != QProcess::NotRunning;
    }

    void stopActivePlugin() {
        if (m_activeProc && m_activeProc->state() != QProcess::NotRunning) {
            m_activeProc->kill();
            m_activeProc->waitForFinished(1500);
            logMsg("⏹ تم إيقاف الإضافة الجارية يدوياً.", "WARN");
        }
    }

    void clearPlugin() {
        m_hasPlugin = false;
        m_boundFields.clear();
        clearLayout(m_presetsLay);
        m_presetsHost->setVisible(false);
        m_titleLbl->setText("اختر إضافة من القائمة لعرض خياراتها وتشغيلها");
        m_metaLbl->clear();
        m_descLbl->setText("أي إضافة تملك ai_enabled: true تُربط تلقائياً بالوكيل الذكي، ويمكن تثبيتها كتبويب علوي مستقل.");
        m_inputsScroll->setWidget(new QWidget());
        m_installDepsBtn->setVisible(false);
        m_openFolderBtn->setVisible(false);
        m_runBtn->setEnabled(false);
    }

    void setPlugin(const LabPluginInfo &p) {
        m_plugin = p;
        m_hasPlugin = true;

        QString icon = p.tabIcon.isEmpty() ? LabPluginRegistry::defaultIconForRuntime(p.runtime) : p.tabIcon;
        m_titleLbl->setText(icon + "  " + p.name);
        m_metaLbl->setText(QString("المعرّف: %1  |  البيئة: %2  |  الخطورة: %3  |  الوكيل AI: %4  |  تبويب علوي: %5")
                               .arg(p.id, p.runtime.toUpper(), p.risk.toUpper(),
                                    p.aiEnabled ? "مفعّل ✔" : "معطّل",
                                    p.asTab ? "مثبّت 📌" : "غير مثبّت"));
        m_descLbl->setText(p.aiDescription);

        m_openFolderBtn->setVisible(QDir(p.pluginDir).exists());
        m_installDepsBtn->setVisible(p.hasRequirements);
        if (p.hasRequirements) {
            m_installDepsBtn->setText(p.depsInstalled
                ? "🐍 تحديث مكتبات الإضافة (مثبتة ✔)"
                : "🐍 تثبيت مكتبات الإضافة (requirements.txt)");
        }

        // بناء أزرار التنفيذ السريعة (presets) إن وُجدت في plugin.json
        clearLayout(m_presetsLay);
        if (!p.presets.isEmpty()) {
            m_presetsHost->setVisible(true);
            for (const auto &act : p.presets) {
                QPushButton *btn = new QPushButton(act.label, m_presetsHost);
                if (act.style == "action") btn->setProperty("class", "ActionBtn");
                else if (act.style == "danger") btn->setProperty("class", "DangerBtn");
                else btn->setProperty("class", "SecondaryBtn");

                QString presetArgs = act.args;
                QString presetTitle = p.name + " — " + act.label;
                connect(btn, &QPushButton::clicked, this, [this, presetArgs, presetTitle]() {
                    runWithArgs(QProcess::splitCommand(presetArgs), presetTitle);
                });
                m_presetsLay->addWidget(btn);
            }
            m_presetsLay->addStretch();
        } else {
            m_presetsHost->setVisible(false);
        }

        // بناء واجهة المدخلات الديناميكية
        m_boundFields.clear();
        QWidget *container = new QWidget();
        container->setStyleSheet("background: transparent;");
        QFormLayout *form = new QFormLayout(container);
        form->setContentsMargins(4, 6, 4, 6);
        form->setSpacing(10);

        if (p.inputs.isEmpty()) {
            QLabel *noInputs = new QLabel("هذه الإضافة تعمل مباشرة بدون مدخلات إلزامية (يمكنك استخدام الأزرار السريعة أو تمرير وسائط بالأسفل).", container);
            noInputs->setStyleSheet("color: #8E918F; border: none;");
            form->addRow(noInputs);
        } else {
            for (const auto &spec : p.inputs) {
                BoundInputField bf;
                bf.spec = spec;
                QLabel *lbl = new QLabel(spec.label + (spec.required ? " *" : "") + ":", container);
                lbl->setStyleSheet("color: #E3E3E3; font-weight: bold; border: none;");

                if (spec.type == "combo") {
                    bf.combo = new QComboBox(container);
                    bf.combo->addItems(spec.options);
                    if (!spec.defaultValue.isEmpty()) bf.combo->setCurrentText(spec.defaultValue);
                    form->addRow(lbl, bf.combo);
                } else if (spec.type == "checkbox") {
                    bf.checkBox = new QCheckBox(spec.label, container);
                    bf.checkBox->setChecked(spec.defaultValue.compare("true", Qt::CaseInsensitive) == 0);
                    bf.checkBox->setStyleSheet("color: #E3E3E3;");
                    form->addRow(new QLabel("", container), bf.checkBox);
                } else if (spec.type == "file" || spec.type == "dir") {
                    QWidget *rowW = new QWidget(container);
                    QHBoxLayout *rowL = new QHBoxLayout(rowW);
                    rowL->setContentsMargins(0, 0, 0, 0);
                    bf.lineEdit = new QLineEdit(spec.defaultValue, rowW);
                    bf.lineEdit->setPlaceholderText(spec.type == "file" ? "اختر ملفاً..." : "اختر مجلداً...");
                    QPushButton *browseBtn = new QPushButton("📂 استعراض", rowW);
                    browseBtn->setProperty("class", "SecondaryBtn");
                    QLineEdit *targetEdit = bf.lineEdit;
                    bool isDir = (spec.type == "dir");
                    connect(browseBtn, &QPushButton::clicked, this, [this, targetEdit, isDir]() {
                        QString path = isDir
                            ? QFileDialog::getExistingDirectory(this, "اختر مجلداً")
                            : QFileDialog::getOpenFileName(this, "اختر ملفاً");
                        if (!path.isEmpty()) targetEdit->setText(path);
                    });
                    rowL->addWidget(bf.lineEdit, 1);
                    rowL->addWidget(browseBtn);
                    form->addRow(lbl, rowW);
                } else {
                    bf.lineEdit = new QLineEdit(spec.defaultValue, container);
                    bf.lineEdit->setPlaceholderText("أدخل " + spec.label + "...");
                    form->addRow(lbl, bf.lineEdit);
                }
                m_boundFields.append(bf);
            }
        }

        m_inputsScroll->setWidget(container);
        m_runBtn->setEnabled(!isRunning());
        if (m_statusBanner) {
            m_statusBanner->setText("● جاهز لتشغيل: " + p.name);
        }
    }

private:
    struct BoundInputField {
        PluginInputSpec spec;
        QLineEdit *lineEdit = nullptr;
        QComboBox *combo = nullptr;
        QCheckBox *checkBox = nullptr;
    };

    LogCallback m_logger;
    MissingModCallback m_onMissingModule;
    bool m_standaloneCard = true;
    bool m_hasPlugin = false;
    LabPluginInfo m_plugin;
    QProcess *m_activeProc = nullptr;
    QList<BoundInputField> m_boundFields;

    QLabel *m_statusBanner = nullptr;
    QLabel *m_titleLbl = nullptr;
    QLabel *m_metaLbl = nullptr;
    QLabel *m_descLbl = nullptr;
    QWidget *m_presetsHost = nullptr;
    QHBoxLayout *m_presetsLay = nullptr;
    QScrollArea *m_inputsScroll = nullptr;
    QLineEdit *m_extraArgsInput = nullptr;
    QPushButton *m_runBtn = nullptr;
    QPushButton *m_installDepsBtn = nullptr;
    QPushButton *m_openFolderBtn = nullptr;
    QPushButton *m_stopBtn = nullptr;

    void logMsg(const QString &msg, const QString &level = "INFO") {
        QString prefix = m_hasPlugin ? ("[Plugin:" + m_plugin.id + "] ") : "[Plugins] ";
        if (m_logger) m_logger(prefix + msg, level);
    }

    static void clearLayout(QLayout *lay) {
        if (!lay) return;
        QLayoutItem *item = nullptr;
        while ((item = lay->takeAt(0)) != nullptr) {
            if (QWidget *w = item->widget()) w->deleteLater();
            delete item;
        }
    }

    void setStatus(const QString &text, bool busy = false, bool isError = false) {
        m_stopBtn->setEnabled(busy);
        m_runBtn->setEnabled(!busy && m_hasPlugin);
        if (!m_statusBanner) return;
        m_statusBanner->setText(text);
        if (isError) {
            m_statusBanner->setStyleSheet("background-color: #3C1919; color: #F2B8B5; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else if (busy) {
            m_statusBanner->setStyleSheet("background-color: #3C2F19; color: #FCD34D; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else {
            m_statusBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        }
    }

    void buildUi() {
        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);

        QFrame *panel = new QFrame(this);
        if (m_standaloneCard) {
            panel->setObjectName("Card");
        } else {
            panel->setStyleSheet("QFrame { background-color: #131314; border: 1px solid #282A2C; border-radius: 10px; }");
        }

        QVBoxLayout *lay = new QVBoxLayout(panel);
        lay->setContentsMargins(16, 14, 16, 14);
        lay->setSpacing(10);

        QHBoxLayout *topRow = new QHBoxLayout();
        m_titleLbl = new QLabel("اختر إضافة من القائمة لعرض خياراتها وتشغيلها", panel);
        m_titleLbl->setStyleSheet("font-size: 16px; font-weight: bold; color: #A8C7FA; border: none;");

        m_openFolderBtn = new QPushButton("📂 مجلد الإضافة", panel);
        m_openFolderBtn->setProperty("class", "SecondaryBtn");
        m_openFolderBtn->setVisible(false);
        connect(m_openFolderBtn, &QPushButton::clicked, this, [this]() {
            if (m_hasPlugin) QDesktopServices::openUrl(QUrl::fromLocalFile(m_plugin.pluginDir));
        });

        topRow->addWidget(m_titleLbl);
        topRow->addStretch();
        topRow->addWidget(m_openFolderBtn);
        lay->addLayout(topRow);

        m_metaLbl = new QLabel("", panel);
        m_metaLbl->setStyleSheet("font-size: 12px; color: #FCD34D; border: none;");
        lay->addWidget(m_metaLbl);

        m_descLbl = new QLabel("", panel);
        m_descLbl->setWordWrap(true);
        m_descLbl->setStyleSheet("font-size: 12px; color: #C4C7C5; border: none;");
        lay->addWidget(m_descLbl);

        if (m_standaloneCard) {
            m_statusBanner = new QLabel("● جاهز للعمل الفوري", panel);
            m_statusBanner->setStyleSheet("background-color: #131314; color: #6DD58C; border: 1px solid #282A2C; border-radius: 8px; padding: 7px 14px; font-weight: bold; font-size: 12px;");
            lay->addWidget(m_statusBanner);
        }

        // صف الأزرار السريعة (Presets)
        m_presetsHost = new QWidget(panel);
        m_presetsHost->setVisible(false);
        m_presetsLay = new QHBoxLayout(m_presetsHost);
        m_presetsLay->setContentsMargins(0, 2, 0, 2);
        m_presetsLay->setSpacing(8);
        lay->addWidget(m_presetsHost);

        m_inputsScroll = new QScrollArea(panel);
        m_inputsScroll->setWidgetResizable(true);
        m_inputsScroll->setFrameShape(QFrame::NoFrame);
        m_inputsScroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");
        lay->addWidget(m_inputsScroll, 1);

        QHBoxLayout *extraRow = new QHBoxLayout();
        QLabel *extraLbl = new QLabel("وسائط إضافية:", panel);
        extraLbl->setStyleSheet("border: none; color: #C4C7C5;");
        m_extraArgsInput = new QLineEdit(panel);
        m_extraArgsInput->setPlaceholderText("اختياري: أي وسائط سطر أوامر إضافية (مثال: --verbose --port COM5)...");
        extraRow->addWidget(extraLbl);
        extraRow->addWidget(m_extraArgsInput, 1);
        lay->addLayout(extraRow);

        QHBoxLayout *btnRow = new QHBoxLayout();
        m_runBtn = new QPushButton("▶️ تشغيل الإضافة الآن", panel);
        m_runBtn->setProperty("class", "ActionBtn");
        m_runBtn->setEnabled(false);
        connect(m_runBtn, &QPushButton::clicked, this, [this]() { runFromForm(); });

        m_installDepsBtn = new QPushButton("🐍 تثبيت مكتبات الإضافة (requirements.txt)", panel);
        m_installDepsBtn->setProperty("class", "SecondaryBtn");
        m_installDepsBtn->setVisible(false);
        connect(m_installDepsBtn, &QPushButton::clicked, this, [this]() { installDeps(); });

        m_stopBtn = new QPushButton("⏹ إيقاف", panel);
        m_stopBtn->setProperty("class", "DangerBtn");
        m_stopBtn->setEnabled(false);
        connect(m_stopBtn, &QPushButton::clicked, this, [this]() { stopActivePlugin(); });

        btnRow->addWidget(m_runBtn);
        btnRow->addWidget(m_installDepsBtn);
        btnRow->addStretch();
        btnRow->addWidget(m_stopBtn);
        lay->addLayout(btnRow);

        outer->addWidget(panel);
    }

    void runFromForm() {
        if (!m_hasPlugin) return;
        QStringList collectedArgs;
        for (const auto &bf : m_boundFields) {
            if (bf.checkBox) {
                if (bf.checkBox->isChecked() && !bf.spec.key.isEmpty()) {
                    collectedArgs << bf.spec.key;
                }
            } else if (bf.combo) {
                QString val = bf.combo->currentText().trimmed();
                if (!val.isEmpty()) {
                    if (!bf.spec.key.isEmpty()) collectedArgs << bf.spec.key;
                    collectedArgs << val;
                }
            } else if (bf.lineEdit) {
                QString val = bf.lineEdit->text().trimmed();
                if (bf.spec.required && val.isEmpty()) {
                    QMessageBox::warning(this, "حقل مطلوب", "يرجى تعبئة الحقل الإلزامي: " + bf.spec.label);
                    return;
                }
                if (!val.isEmpty()) {
                    if (!bf.spec.key.isEmpty()) collectedArgs << bf.spec.key;
                    collectedArgs << val;
                }
            }
        }
        QString extraStr = m_extraArgsInput->text().trimmed();
        if (!extraStr.isEmpty()) {
            collectedArgs.append(QProcess::splitCommand(extraStr));
        }
        runWithArgs(collectedArgs, m_plugin.name);
    }

    void runWithArgs(const QStringList &argsList, const QString &taskTitle) {
        if (!m_hasPlugin) return;
        if (isRunning()) {
            QMessageBox::information(this, "قيد التنفيذ", "توجد عملية تعمل حالياً في هذه الإضافة؛ انتظر انتهاءها أو أوقفها أولاً.");
            return;
        }

        if (m_plugin.risk == "critical") {
            auto ans = QMessageBox::warning(this, "تأكيد إضافة حساسة",
                "هذه الإضافة مصنّفة كإجراء حرج (Critical):\n\n" + taskTitle + "\nهل تريد المتابعة والتنفيذ؟",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }

        if (m_plugin.hasRequirements && !m_plugin.depsInstalled) {
            logMsg("⏳ تم رصد requirements.txt — جاري تثبيت المكتبات تلقائياً لأول مرة...", "WARN");
            QString reqPath = m_plugin.pluginDir + "/requirements.txt";
            QProcess pip;
            pip.setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
            pip.start(LabRuntimeManager::instance().pythonExe(),
                      {"-m", "pip", "install", "--no-warn-script-location", "--prefer-binary", "-r", reqPath});
            pip.waitForFinished(120000);
            if (pip.exitCode() == 0) {
                QFile mark(m_plugin.pluginDir + "/.deps_installed");
                if (mark.open(QIODevice::WriteOnly)) { mark.write("ok"); mark.close(); }
                m_plugin.depsInstalled = true;
                logMsg("✔ اكتمل تثبيت مكتبات الإضافة بنجاح.", "SUCCESS");
            }
        }

        QString prog;
        QStringList finalArgs;
        if (!LabPluginRegistry::instance().buildExecutionCommand(m_plugin, argsList, prog, finalArgs)) {
            QMessageBox::warning(this, "خطأ بيئة", "نوع التشغيل غير مدعوم: " + m_plugin.runtime);
            return;
        }

        launchAsync(prog, finalArgs, m_plugin.pluginDir, taskTitle);
    }

    void installDeps() {
        if (!m_hasPlugin || isRunning()) return;
        QString reqPath = m_plugin.pluginDir + "/requirements.txt";
        if (!QFile::exists(reqPath)) return;
        auto &rm = LabRuntimeManager::instance();
        rm.ensurePythonSiteReady();
        launchAsync(rm.pythonExe(),
                    {"-m", "pip", "install", "--no-warn-script-location", "--prefer-binary", "-r", reqPath},
                    m_plugin.pluginDir, "تثبيت مكتبات " + m_plugin.name, m_plugin.pluginDir + "/.deps_installed");
    }

    void launchAsync(const QString &program, const QStringList &args,
                     const QString &workDir, const QString &taskTitle,
                     const QString &markerPath = QString()) {
        m_activeProc = new QProcess(this);
        m_activeProc->setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
        if (QDir(workDir).exists()) m_activeProc->setWorkingDirectory(workDir);

        setStatus("⏳ جاري تشغيل: " + taskTitle, true, false);
        logMsg("تشغيل [" + taskTitle + "]: " + program + " " + args.join(" "), "INFO");

        connect(m_activeProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_activeProc) return;
            QString out = QString::fromUtf8(m_activeProc->readAllStandardOutput()).trimmed();
            for (const QString &l : out.split('\n', Qt::SkipEmptyParts)) logMsg(l.trimmed(), "OUTPUT");
        });

        connect(m_activeProc, &QProcess::readyReadStandardError, this, [this]() {
            if (!m_activeProc) return;
            QString err = QString::fromUtf8(m_activeProc->readAllStandardError()).trimmed();
            static const QRegularExpression modRx("No module named ['\"]([^'\"\\.]+)");
            for (const QString &l : err.split('\n', Qt::SkipEmptyParts)) {
                QString clean = l.trimmed();
                logMsg(clean, "WARN");
                QRegularExpressionMatch m = modRx.match(clean);
                if (m.hasMatch() && m_onMissingModule) {
                    m_onMissingModule(m.captured(1));
                }
            }
        });

        connect(m_activeProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, taskTitle, markerPath](int code, QProcess::ExitStatus) {
            if (code == 0) {
                if (!markerPath.isEmpty()) {
                    QFile mark(markerPath);
                    if (mark.open(QIODevice::WriteOnly)) { mark.write("ok"); mark.close(); }
                    m_plugin.depsInstalled = true;
                }
                setStatus("✔ اكتمل التنفيذ بنجاح: " + taskTitle, false, false);
                logMsg("✔ اكتمل: " + taskTitle, "SUCCESS");
            } else {
                setStatus("⚠ انتهى التنفيذ برمز (" + QString::number(code) + "): " + taskTitle, false, true);
                logMsg("انتهى التنفيذ برمز خروج: " + QString::number(code), "ERROR");
            }
            if (m_activeProc) {
                m_activeProc->deleteLater();
                m_activeProc = nullptr;
            }
        });

        m_activeProc->start(program, args);
    }
};

// ============================================================================
// 3. واجهة تبويب: مدير الإضافات الديناميكي (PluginManagerPage)
// ============================================================================
class PluginManagerPage : public QWidget {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;
    using PinTabCallback = std::function<void(const LabPluginInfo&)>;

    explicit PluginManagerPage(LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)) {
        buildUi();
        refreshPluginsList();
    }

    ~PluginManagerPage() override {
        stopActiveJobs();
    }

    // ربط اختياري مع main.cpp لإنشاء التبويب العلوي فور الضغط على (تثبيت كتبويب علوي) دون إعادة التشغيل
    void setOnPinTabCallback(PinTabCallback cb) {
        m_onPinTab = std::move(cb);
    }

private:
    LogCallback m_logger;
    PinTabCallback m_onPinTab;
    QProcess *m_pipProc = nullptr;
    QList<LabPluginInfo> m_plugins;
    int m_selectedIndex = -1;

    QLabel *m_statusBanner = nullptr;
    QLineEdit *m_searchInput = nullptr;
    QListWidget *m_listWidget = nullptr;
    QPushButton *m_pinTabBtn = nullptr;
    PluginRunnerWidget *m_runner = nullptr;

    QLineEdit *m_quickPkgInput = nullptr;
    QPushButton *m_quickPipBtn = nullptr;

    void logMsg(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[Plugins] " + msg, level);
    }

    void stopActiveJobs() {
        if (m_runner) m_runner->stopActivePlugin();
        if (m_pipProc && m_pipProc->state() != QProcess::NotRunning) {
            m_pipProc->kill();
            m_pipProc->waitForFinished(1500);
        }
    }

    void setStatus(const QString &text, bool busy = false, bool isError = false) {
        m_statusBanner->setText(text);
        if (m_quickPipBtn) m_quickPipBtn->setEnabled(!busy);
        if (isError) {
            m_statusBanner->setStyleSheet("background-color: #3C1919; color: #F2B8B5; border-radius: 8px; padding: 7px 14px; font-weight: bold; font-size: 12px;");
        } else if (busy) {
            m_statusBanner->setStyleSheet("background-color: #3C2F19; color: #FCD34D; border-radius: 8px; padding: 7px 14px; font-weight: bold; font-size: 12px;");
        } else {
            m_statusBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border-radius: 8px; padding: 7px 14px; font-weight: bold; font-size: 12px;");
        }
    }

    void buildUi() {
        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);

        QFrame *card = new QFrame(this);
        card->setObjectName("Card");
        QVBoxLayout *layout = new QVBoxLayout(card);
        layout->setContentsMargins(18, 14, 18, 14);
        layout->setSpacing(10);

        // الشريط العلوي
        QHBoxLayout *hdr = new QHBoxLayout();
        QLabel *title = new QLabel("🧩 مدير الإضافات والتبويبات الديناميكية (Drop-In Plugins & Live Tabs)", card);
        title->setStyleSheet("font-size: 15px; font-weight: bold; color: #E3E3E3;");

        QPushButton *importBtn = new QPushButton("📥 استيراد إضافة (.zip / .py / .ps1 / .exe)", card);
        importBtn->setProperty("class", "ActionBtn");
        connect(importBtn, &QPushButton::clicked, this, [this]() { importNewPluginFile(); });

        m_pinTabBtn = new QPushButton("📌 تثبيت كتبويب علوي", card);
        m_pinTabBtn->setProperty("class", "SecondaryBtn");
        m_pinTabBtn->setEnabled(false);
        connect(m_pinTabBtn, &QPushButton::clicked, this, [this]() { toggleSelectedAsTab(); });

        QPushButton *sampleBtn = new QPushButton("✨ إنشاء مثال (كتبويب)", card);
        sampleBtn->setProperty("class", "SecondaryBtn");
        connect(sampleBtn, &QPushButton::clicked, this, [this]() { createSamplePluginTemplate(); });

        QPushButton *openDirBtn = new QPushButton("📂 مجلد Plugins", card);
        openDirBtn->setProperty("class", "SecondaryBtn");
        connect(openDirBtn, &QPushButton::clicked, this, []() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(LabPluginRegistry::instance().pluginsRootDir()));
        });

        QPushButton *refreshBtn = new QPushButton("🔄 تحديث", card);
        refreshBtn->setProperty("class", "SecondaryBtn");
        connect(refreshBtn, &QPushButton::clicked, this, [this]() { refreshPluginsList(); });

        hdr->addWidget(title);
        hdr->addStretch();
        hdr->addWidget(importBtn);
        hdr->addWidget(m_pinTabBtn);
        hdr->addWidget(sampleBtn);
        hdr->addWidget(openDirBtn);
        hdr->addWidget(refreshBtn);
        layout->addLayout(hdr);

        m_statusBanner = new QLabel("● ضع أي سكربت أو ملف .zip أو مجلد يحتوي على plugin.json داخل Plugins/ ثم اضغط (تحديث).", card);
        m_statusBanner->setStyleSheet("background-color: #131314; color: #A8C7FA; border: 1px solid #282A2C; border-radius: 8px; padding: 7px 14px; font-weight: bold; font-size: 12px;");
        layout->addWidget(m_statusBanner);

        QSplitter *splitter = new QSplitter(Qt::Horizontal, card);

        // القائمة والبحث
        QWidget *leftPane = new QWidget(splitter);
        QVBoxLayout *leftLay = new QVBoxLayout(leftPane);
        leftLay->setContentsMargins(0, 0, 0, 0);
        leftLay->setSpacing(8);

        m_searchInput = new QLineEdit(leftPane);
        m_searchInput->setPlaceholderText("🔍 بحث في الإضافات...");
        connect(m_searchInput, &QLineEdit::textChanged, this, [this]() { filterListDisplay(); });
        leftLay->addWidget(m_searchInput);

        m_listWidget = new QListWidget(leftPane);
        m_listWidget->setStyleSheet(R"CSS(
            QListWidget {
                background-color: #131314;
                border: 1px solid #282A2C;
                border-radius: 10px;
                color: #E3E3E3;
                padding: 5px;
                font-size: 13px;
            }
            QListWidget::item {
                padding: 9px 10px;
                border-radius: 8px;
                margin-bottom: 3px;
            }
            QListWidget::item:selected {
                background-color: #004A77;
                color: #C2E7FF;
                font-weight: bold;
            }
            QListWidget::item:hover {
                background-color: #282A2C;
            }
        )CSS");
        connect(m_listWidget, &QListWidget::currentRowChanged, this, [this](int) { onPluginSelected(); });
        leftLay->addWidget(m_listWidget, 1);

        // لوحة التشغيل الموحدة
        m_runner = new PluginRunnerWidget(m_logger, false, splitter);
        m_runner->setOnMissingModuleCallback([this](const QString &missingMod) {
            if (m_quickPkgInput) {
                m_quickPkgInput->setText(missingMod);
                logMsg("💡 تم رصد مكتبة ناقصة (" + missingMod + ") وتجهيزها في شريط التثبيت السريع بالأسفل.", "WARN");
            }
        });

        splitter->addWidget(leftPane);
        splitter->addWidget(m_runner);
        splitter->setSizes({290, 620});
        layout->addWidget(splitter, 1);

        // شريط التثبيت السريع للمكتبات (pip / .whl / .txt / .dll)
        QFrame *quickLibBar = new QFrame(card);
        quickLibBar->setStyleSheet("QFrame { background-color: #131314; border: 1px solid #282A2C; border-radius: 10px; }");
        QHBoxLayout *libLay = new QHBoxLayout(quickLibBar);
        libLay->setContentsMargins(12, 8, 12, 8);
        libLay->setSpacing(8);

        QLabel *libLbl = new QLabel("📦 تثبيت مكتبة ناقصة:", quickLibBar);
        libLbl->setStyleSheet("color: #FCD34D; font-weight: bold; font-size: 12px; border: none;");

        m_quickPkgInput = new QLineEdit(quickLibBar);
        m_quickPkgInput->setPlaceholderText("اكتب اسم مكتبة Python أو أكثر (مثال: pyusb pyserial capstone)...");
        connect(m_quickPkgInput, &QLineEdit::returnPressed, this, [this]() { installQuickPythonPackage(); });

        m_quickPipBtn = new QPushButton("⬇️ تثبيت (pip)", quickLibBar);
        m_quickPipBtn->setProperty("class", "ActionBtn");
        connect(m_quickPipBtn, &QPushButton::clicked, this, [this]() { installQuickPythonPackage(); });

        QPushButton *whlBtn = new QPushButton("📄 ملف .whl / .txt", quickLibBar);
        whlBtn->setProperty("class", "SecondaryBtn");
        connect(whlBtn, &QPushButton::clicked, this, [this]() { installOfflineWheelOrReq(); });

        QPushButton *dllBtn = new QPushButton("🧩 حقن .dll", quickLibBar);
        dllBtn->setProperty("class", "SecondaryBtn");
        connect(dllBtn, &QPushButton::clicked, this, [this]() { injectSharedDllFile(); });

        libLay->addWidget(libLbl);
        libLay->addWidget(m_quickPkgInput, 1);
        libLay->addWidget(m_quickPipBtn);
        libLay->addWidget(whlBtn);
        libLay->addWidget(dllBtn);
        layout->addWidget(quickLibBar);

        outer->addWidget(card);
    }

    void refreshPluginsList() {
        auto &reg = LabPluginRegistry::instance();
        QStringList zipLogs = reg.autoExtractPendingZips();
        for (const QString &zl : zipLogs) logMsg(zl, zl.startsWith("✔") ? "SUCCESS" : "ERROR");

        m_plugins = reg.scanAllPlugins();
        filterListDisplay();

        int tabCount = 0;
        for (const auto &p : m_plugins) if (p.asTab) ++tabCount;

        setStatus(QString("✔ تم رصد %1 إضافة داخل Plugins/ (%2 منها مثبّتة كتبويب علوي، وكلها مربوطة بالوكيل الذكي).")
                      .arg(m_plugins.size()).arg(tabCount), false, false);
    }

    void filterListDisplay() {
        QString q = m_searchInput->text().trimmed().toLower();
        m_listWidget->clear();

        for (int i = 0; i < m_plugins.size(); ++i) {
            const auto &p = m_plugins[i];
            if (!q.isEmpty() && !p.name.toLower().contains(q) &&
                !p.category.toLower().contains(q) && !p.aiDescription.toLower().contains(q)) {
                continue;
            }
            QString icon = p.tabIcon.isEmpty() ? LabPluginRegistry::defaultIconForRuntime(p.runtime) : p.tabIcon;
            QString tags;
            if (p.asTab) tags += " [📌تبويب]";
            if (p.aiEnabled) tags += " [AI]";
            QListWidgetItem *item = new QListWidgetItem(
                QString("%1  %2%3\n    التصنيف: %4").arg(icon, p.name, tags, p.category),
                m_listWidget);
            item->setData(Qt::UserRole, i);
        }

        if (m_listWidget->count() > 0) {
            m_listWidget->setCurrentRow(0);
        } else {
            m_selectedIndex = -1;
            m_pinTabBtn->setEnabled(false);
            m_runner->clearPlugin();
        }
    }

    void onPluginSelected() {
        QListWidgetItem *item = m_listWidget->currentItem();
        if (!item) {
            m_selectedIndex = -1;
            m_pinTabBtn->setEnabled(false);
            m_runner->clearPlugin();
            return;
        }
        int idx = item->data(Qt::UserRole).toInt();
        if (idx < 0 || idx >= m_plugins.size()) return;
        m_selectedIndex = idx;

        const LabPluginInfo &p = m_plugins[idx];
        m_runner->setPlugin(p);
        m_pinTabBtn->setEnabled(true);
        m_pinTabBtn->setText(p.asTab ? "📍 إلغاء التثبيت من الأعلى" : "📌 تثبيت كتبويب علوي");
    }

    void toggleSelectedAsTab() {
        if (m_selectedIndex < 0 || m_selectedIndex >= m_plugins.size()) return;
        LabPluginInfo &p = m_plugins[m_selectedIndex];
        bool newState = !p.asTab;

        if (!LabPluginRegistry::instance().setPluginAsTab(p, newState)) {
            QMessageBox::warning(this, "تعذر الحفظ", "لم يتمكن البرنامج من كتابة ملف plugin.json لهذه الإضافة.");
            return;
        }

        logMsg(newState
            ? ("📌 تم تثبيت الإضافة كتبويب علوي مستقل: " + p.name)
            : ("📍 تم إلغاء التبويب العلوي للإضافة (سيُخفى عند إعادة التشغيل): " + p.name), "SUCCESS");

        if (newState && m_onPinTab) {
            m_onPinTab(p);
        } else if (newState) {
            QMessageBox::information(this, "تم التثبيت بنجاح",
                "تم تفعيل التبويب المستقل في plugin.json؛ سيظهر التبويب الجديد في الشريط العلوي عند إعادة تشغيل الأداة.");
        }

        refreshPluginsList();
    }

    void importNewPluginFile() {
        QString file = QFileDialog::getOpenFileName(
            this, "اختر إضافة للاستيراد (.zip أو سكربت أو أداة)",
            "", "Plugins (*.zip *.py *.ps1 *.bat *.cmd *.exe *.jar);;All Files (*.*)");
        if (file.isEmpty()) return;

        QFileInfo fi(file);
        QString dest = LabPluginRegistry::instance().pluginsRootDir() + "/" + fi.fileName();
        if (QFile::exists(dest)) QFile::remove(dest);

        if (QFile::copy(file, dest)) {
            logMsg("📥 تم استيراد الإضافة إلى Plugins/: " + fi.fileName(), "SUCCESS");
            refreshPluginsList();
        } else {
            QMessageBox::warning(this, "خطأ نسخ", "تعذر نسخ الملف إلى مجلد Plugins/!");
        }
    }

    void createSamplePluginTemplate() {
        QString dirPath = LabPluginRegistry::instance().pluginsRootDir() + "/device_quick_audit";
        QDir().mkpath(dirPath);

        QFile mf(dirPath + "/plugin.json");
        if (mf.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            QString json = R"JSON({
  "id": "device_quick_audit",
  "name": "فحص سريع لمعلومات الجهاز",
  "category": "تشخيص سريع",
  "runtime": "python",
  "entry": "audit.py",
  "risk": "safe",
  "ai_enabled": true,
  "ai_description": "إضافة تقرأ معلومات الموديل والإصدار وحالة البطارية والشبكة عبر ADB في خطوة واحدة.",
  "as_tab": true,
  "tab_title": "فحص سريع",
  "tab_icon": "🩺",
  "tab_color": "#0EA5E9",
  "presets": [
    { "label": "⚡ فحص شامل", "args": "--section all", "style": "action" },
    { "label": "🔋 البطارية فقط", "args": "--section battery", "style": "secondary" },
    { "label": "📶 الشبكة فقط", "args": "--section network", "style": "secondary" }
  ],
  "inputs": [
    {
      "key": "--section",
      "label": "نوع الفحص",
      "type": "combo",
      "options": ["all", "battery", "network"],
      "default": "all"
    },
    {
      "key": "--note",
      "label": "ملاحظة اختيارية للتقرير",
      "type": "text",
      "required": false
    }
  ]
}
)JSON";
            mf.write(json.toUtf8());
            mf.close();
        }

        QFile pf(dirPath + "/audit.py");
        if (pf.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            QString py = R"PY(import argparse, subprocess

def run_adb(args):
    try:
        r = subprocess.run(["adb"] + args, capture_output=True, text=True, timeout=8)
        return (r.stdout or r.stderr).strip()
    except Exception as e:
        return f"ERROR: {e}"

parser = argparse.ArgumentParser()
parser.add_argument("--section", default="all")
parser.add_argument("--note", default="")
a = parser.parse_args()

print("=== AbdullahTool Dynamic Plugin: Device Quick Audit ===")
if a.note:
    print(f"Note: {a.note}")

if a.section in ("all", "battery"):
    print("Model:", run_adb(["shell", "getprop", "ro.product.model"]))
    print("Android:", run_adb(["shell", "getprop", "ro.build.version.release"]))
    bat = [l.strip() for l in run_adb(["shell", "dumpsys", "battery"]).splitlines() if "level:" in l or "temperature:" in l]
    print("Battery:", " | ".join(bat))

if a.section in ("all", "network"):
    print("SIM Operator:", run_adb(["shell", "getprop", "gsm.operator.alpha"]))
    print("Baseband:", run_adb(["shell", "getprop", "gsm.version.baseband"]))

print("=== Done ===")
)PY";
            pf.write(py.toUtf8());
            pf.close();
        }

        logMsg("✨ تم إنشاء الإضافة التجريبية (مع تفعيل التبويب العلوي) في: " + dirPath, "SUCCESS");
        refreshPluginsList();

        LabPluginInfo created;
        if (m_onPinTab && LabPluginRegistry::instance().findById("device_quick_audit", created)) {
            m_onPinTab(created);
        }
    }

    void runPipAsync(const QStringList &args, const QString &workDir, const QString &taskTitle) {
        if (m_pipProc && m_pipProc->state() != QProcess::NotRunning) {
            QMessageBox::information(this, "قيد التنفيذ", "توجد عملية تثبيت جارية حالياً؛ يرجى الانتظار.");
            return;
        }
        auto &rm = LabRuntimeManager::instance();
        rm.ensurePythonSiteReady();

        m_pipProc = new QProcess(this);
        m_pipProc->setProcessEnvironment(rm.buildEnhancedEnvironment());
        if (QDir(workDir).exists()) m_pipProc->setWorkingDirectory(workDir);
        m_pipProc->setProcessChannelMode(QProcess::MergedChannels);

        setStatus("⏳ جاري: " + taskTitle, true, false);
        logMsg("تشغيل pip: " + args.join(" "), "INFO");

        connect(m_pipProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_pipProc) return;
            QString out = QString::fromUtf8(m_pipProc->readAllStandardOutput()).trimmed();
            for (const QString &l : out.split('\n', Qt::SkipEmptyParts)) logMsg(l.trimmed(), "OUTPUT");
        });

        connect(m_pipProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, taskTitle](int code, QProcess::ExitStatus) {
            setStatus(code == 0 ? ("✔ اكتمل بنجاح: " + taskTitle) : ("⚠ انتهى برمز (" + QString::number(code) + "): " + taskTitle),
                      false, code != 0);
            logMsg(code == 0 ? ("✔ اكتمل: " + taskTitle) : ("✖ فشل برمز: " + QString::number(code)),
                   code == 0 ? "SUCCESS" : "ERROR");
            if (m_pipProc) { m_pipProc->deleteLater(); m_pipProc = nullptr; }
        });

        m_pipProc->start(rm.pythonExe(), args);
    }

    void installQuickPythonPackage() {
        QString raw = m_quickPkgInput->text().trimmed();
        if (raw.isEmpty()) {
            QMessageBox::warning(this, "تنبيه", "اكتب اسم المكتبة المطلوبة أولاً (مثال: pyusb pyserial).");
            return;
        }
        auto &rm = LabRuntimeManager::instance();
        QStringList args = {"-m", "pip", "install", "--no-warn-script-location", "--prefer-binary"};
        args.append(QProcess::splitCommand(raw));
        runPipAsync(args, QFileInfo(rm.pythonExe()).absolutePath(), "تثبيت مكتبة Python: " + raw);
    }

    void installOfflineWheelOrReq() {
        QString file = QFileDialog::getOpenFileName(
            this, "اختر ملف مكتبة (.whl / .tar.gz / requirements.txt)",
            "", "Python Packages (*.whl *.tar.gz *.txt);;All Files (*.*)");
        if (file.isEmpty()) return;

        auto &rm = LabRuntimeManager::instance();
        QString sitePkgs = QFileInfo(rm.pythonExe()).absolutePath() + "/Lib/site-packages";
        QDir().mkpath(sitePkgs);

        QStringList args;
        if (file.endsWith(".whl", Qt::CaseInsensitive)) {
            // تثبيت أوفلاين قسري داخل بيئة الأداة لمنع تجاهل الحزم المثبتة أو الناقصة
            args = {"-m", "pip", "install", "--no-warn-script-location",
                    "--no-index", "--no-deps", "--force-reinstall", "--target", sitePkgs, file};
        } else if (file.endsWith(".txt", Qt::CaseInsensitive)) {
            args = {"-m", "pip", "install", "--no-warn-script-location", "--prefer-binary", "-r", file};
        } else {
            args = {"-m", "pip", "install", "--no-warn-script-location",
                    "--no-index", "--no-deps", "--force-reinstall", file};
        }

        runPipAsync(args, QFileInfo(file).absolutePath(), "تثبيت محلي: " + QFileInfo(file).fileName());
    }

    void injectSharedDllFile() {
        QString dllFile = QFileDialog::getOpenFileName(
            this, "اختر ملف DLL لحقنه في بيئة الأداة",
            "", "Dynamic Link Library (*.dll);;All Files (*.*)");
        if (dllFile.isEmpty()) return;

        auto &rm = LabRuntimeManager::instance();
        QString fileName = QFileInfo(dllFile).fileName();
        QStringList targets = {
            QFileInfo(rm.pythonExe()).absolutePath() + "/" + fileName,
            rm.envDir() + "/Binaries/" + fileName
        };

        int copied = 0;
        for (const QString &dst : targets) {
            QDir().mkpath(QFileInfo(dst).absolutePath());
            if (QFile::exists(dst)) QFile::remove(dst);
            if (QFile::copy(dllFile, dst)) copied++;
        }

        if (copied > 0) {
            logMsg(QString("✔ تم حقن %1 في Runtime/python و Binaries بنجاح.").arg(fileName), "SUCCESS");
            QMessageBox::information(this, "تم الحقن بنجاح",
                QString("تم نسخ %1 إلى مجلدات التشغيل (Runtime/python و Binaries) وأصبح جاهزاً للاستخدام فوراً.").arg(fileName));
        } else {
            QMessageBox::warning(this, "فشل النسخ", "تعذر نسخ ملف الـ DLL إلى مجلدات الأداة.");
        }
    }
};
