#pragma once

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFileDialog>
#include <QMessageBox>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QSettings>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <functional>

struct RuntimeItemStatus {
    QString name;
    QString category;
    QString resolvedPath;
    bool available = false;
    QString note;
};

struct LoaderMatchResult {
    bool found = false;
    QString filename;
    QString localPath;
    QString downloadUrl;
    QString vendor;
    QString memory;
    QString matchReason;
};

class LabRuntimeManager {
public:
    static LabRuntimeManager& instance() {
        static LabRuntimeManager inst;
        return inst;
    }

    QString appDir() const {
        return QCoreApplication::applicationDirPath();
    }

    // المسار المخصص المحفوظ من قبل المستخدم (إن وُجد)
    QString customEnvDirSetting() const {
        QSettings s("AbdullahToolCorp", "AbdullahToolPro");
        return s.value("LabEnvRootDir").toString().trimmed();
    }

    // تحديد مجلد البيئات الفعّال وفق الأولوية الهجينة الذكية
    QString envDir() const {
        // 1. المسار المخصص المحفوظ في الإعدادات
        QString custom = customEnvDirSetting();
        if (!custom.isEmpty() && QDir(custom).exists()) {
            return QDir::cleanPath(custom);
        }

        // 2. الوضع المحمول (إذا كانت البيئات موضوعة بجانب AbdullahTool.exe)
        QString local = appDir();
        if (QDir(local + "/Runtime/python").exists() ||
            QDir(local + "/Engines/mtkclient").exists() ||
            QFile::exists(local + "/Binaries/platform-tools/adb.exe")) {
            return local;
        }

        // 3. المسارات الثابتة الافتراضية على الكمبيوتر
        for (const QString &defPath : {"C:/AbdullahTool_Env", "D:/AbdullahTool_Env"}) {
            if (QDir(defPath).exists()) return defPath;
        }

        // 4. احتياطي: مجلد البرنامج
        return local;
    }

    // التحقق من وجود نواة البيئات فعلياً داخل envDir()
    bool isEnvPackDetected() const {
        const QString root = envDir();
        return QFile::exists(root + "/Runtime/python/python.exe") ||
               QFile::exists(root + "/Binaries/platform-tools/adb.exe") ||
               QDir(root + "/Engines/mtkclient").exists();
    }

    // وصف نصي للوضع الحالي يظهر في واجهة مركز البيئات
    QString envModeDescription() const {
        QString custom = customEnvDirSetting();
        if (!custom.isEmpty() && QDir(custom).exists()) {
            return isEnvPackDetected()
                ? "✔ وضع هجين خارجي (مجلد مخصص ثابت ومكتمل)"
                : "⚠ مجلد خارجي محدد لكنه لا يحتوي على ملفات LabPack بعد";
        }
        QString active = envDir();
        if (active == appDir() && isEnvPackDetected()) {
            return "✔ وضع محمول (Portable — البيئات بجانب البرنامج)";
        }
        if (active != appDir() && isEnvPackDetected()) {
            return "✔ وضع هجين تلقائي (تم العثور على " + QDir::toNativeSeparators(active) + ")";
        }
        return "⚠ لم يتم العثور على حزمة البيئات (LabPack) — اختر المجلد أو استورد ملف .7z";
    }

    void setCustomEnvDir(const QString &dirPath) {
        QSettings s("AbdullahToolCorp", "AbdullahToolPro");
        s.setValue("LabEnvRootDir", QDir::cleanPath(dirPath));
        ensureWorkspaces();
        ensurePythonSiteReady();
    }

    void resetToAutoEnvDir() {
        QSettings s("AbdullahToolCorp", "AbdullahToolPro");
        s.remove("LabEnvRootDir");
        ensureWorkspaces();
        ensurePythonSiteReady();
    }

    QString pluginsDir() const {
        QString p = envDir() + "/Plugins";
        QDir().mkpath(p);
        return p;
    }

    // إنشاء هيكل مجلدات العمل وملفات القواعد الافتراضية تلقائياً عند التشغيل
    void ensureWorkspaces() const {
        const QString root = envDir();
        const QStringList dirs = {
            root + "/Runtime/python",
            root + "/Runtime/jre",
            root + "/Runtime/drivers",
            root + "/Binaries/platform-tools",
            root + "/Binaries/scrcpy",
            root + "/Engines/mtkclient",
            root + "/Engines/edl",
            root + "/Engines/payload_dumper",
            root + "/Engines/wab_tools",
            root + "/DataFiles/Qualcomm_Loaders",
            root + "/DataFiles/MTK_Loaders",
            root + "/Plugins",
            root + "/Workspaces/Backups",
            root + "/Workspaces/Dumps",
            root + "/Workspaces/Reports",
            root + "/Workspaces/Extracted_Payloads"
        };
        for (const QString &d : dirs) {
            QDir().mkpath(d);
        }

        // إنشاء ملف خبرة الوكيل الشخصي إذا لم يكن موجوداً
        QString pbPath = playbooksJson();
        if (!QFile::exists(pbPath)) {
            QJsonObject initObj;
            initObj["schema_version"] = 1;
            initObj["playbooks"] = QJsonArray();
            QFile f(pbPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                f.write(QJsonDocument(initObj).toJson(QJsonDocument::Indented));
                f.close();
            }
        }
    }

    // --- اكتشاف المسارات الفعلية للبيئات والمحركات ---
    QString pythonExe() const {
        QStringList cands = {
            envDir() + "/Runtime/python/python.exe",
            envDir() + "/Runtime/venv/Scripts/python.exe",
            appDir() + "/Runtime/python/python.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        QString sysPy = QStandardPaths::findExecutable("python");
        return sysPy.isEmpty() ? "python" : sysPy;
    }

    QString javaExe() const {
        QStringList cands = {
            envDir() + "/Runtime/jre/bin/java.exe",
            appDir() + "/Runtime/jre/bin/java.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        QString sysJava = QStandardPaths::findExecutable("java");
        return sysJava.isEmpty() ? "java" : sysJava;
    }

    QString adbExe() const {
        QStringList cands = {
            envDir() + "/Binaries/platform-tools/adb.exe",
            envDir() + "/platform-tools/adb.exe",
            appDir() + "/Binaries/platform-tools/adb.exe",
            appDir() + "/platform-tools/adb.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return "adb";
    }

    QString fastbootExe() const {
        QStringList cands = {
            envDir() + "/Binaries/platform-tools/fastboot.exe",
            envDir() + "/platform-tools/fastboot.exe",
            appDir() + "/Binaries/platform-tools/fastboot.exe",
            appDir() + "/platform-tools/fastboot.exe",
            appDir() + "/frp_vivo/fastboot.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return "fastboot";
    }

    QString scrcpyExe() const {
        QStringList cands = {
            envDir() + "/Binaries/scrcpy/scrcpy.exe",
            appDir() + "/Binaries/scrcpy/scrcpy.exe",
            appDir() + "/scrcpy/scrcpy.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString uadCliExe() const {
        QStringList cands = {
            envDir() + "/Binaries/uad-cli.exe",
            appDir() + "/Binaries/uad-cli.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString abeJar() const {
        QStringList cands = {
            envDir() + "/Binaries/abe.jar",
            appDir() + "/Binaries/abe.jar"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString devconExe() const {
        QStringList cands = {
            envDir() + "/Binaries/devcon-x64.exe",
            appDir() + "/Binaries/devcon-x64.exe",
            appDir() + "/devcon-x64.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString mtkScript() const {
        QStringList cands = {
            envDir() + "/Engines/mtkclient/mtk.py",
            appDir() + "/Engines/mtkclient/mtk.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }
    
    QString mtkDaemonScript() const {
        QStringList cands = {
            envDir() + "/scripts/mtk_daemon.py",
            appDir() + "/scripts/mtk_daemon.py",
            envDir() + "/Engines/mtkclient/mtk_daemon.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString mtkGuiScript() const {
        QStringList cands = {
            envDir() + "/Engines/mtkclient/mtk_gui.py",
            appDir() + "/Engines/mtkclient/mtk_gui.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString mtkInstallerScript() const {
        QStringList cands = {
            envDir() + "/Engines/mtkclient_installer/mtkclient_installer.py",
            appDir() + "/Engines/mtkclient_installer/mtkclient_installer.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString edlScript() const {
        QStringList cands = {
            envDir() + "/Engines/edl/edl.py",
            envDir() + "/Engines/edl/edl",
            appDir() + "/Engines/edl/edl.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString payloadDumperScript() const {
        QStringList cands = {
            envDir() + "/Engines/payload_dumper/payload_dumper.py",
            appDir() + "/Engines/payload_dumper/payload_dumper.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString loaderIndexerScript() const {
        QStringList cands = {
            envDir() + "/scripts/build_loaders_index.py",
            envDir() + "/Engines/build_loaders_index.py",
            appDir() + "/scripts/build_loaders_index.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString uadListsJson() const { return envDir() + "/DataFiles/uad_lists.json"; }
    QString loadersIndexJson() const { return envDir() + "/DataFiles/loaders_index.json"; }
    QString playbooksJson() const { return envDir() + "/DataFiles/ai_playbooks.json"; }
    QString qualcommLoadersDir() const { return envDir() + "/DataFiles/Qualcomm_Loaders"; }
    QString workspacesDir() const { return envDir() + "/Workspaces"; }

    // تجهيز بيئة تنفيذ موحدة تضع جميع البيئات المعزولة في مقدمة PATH
    QProcessEnvironment buildEnhancedEnvironment() const {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        const QString root = envDir();
        QStringList extraPaths;

        QString pyDir = QFileInfo(pythonExe()).absolutePath();
        if (QDir(pyDir).exists()) {
            extraPaths << QDir::toNativeSeparators(pyDir);
            extraPaths << QDir::toNativeSeparators(pyDir + "/Scripts");
        }
        QString javaDir = QFileInfo(javaExe()).absolutePath();
        if (QDir(javaDir).exists()) {
            extraPaths << QDir::toNativeSeparators(javaDir);
        }
        extraPaths << QDir::toNativeSeparators(root + "/Binaries");
        extraPaths << QDir::toNativeSeparators(root + "/Binaries/scrcpy");
        extraPaths << QDir::toNativeSeparators(QFileInfo(adbExe()).absolutePath());

        QStringList pyPaths = {
            QDir::toNativeSeparators(root + "/Engines/mtkclient"),
            QDir::toNativeSeparators(root + "/Engines/edl"),
            QDir::toNativeSeparators(root + "/Engines/payload_dumper")
        };
        if (!env.value("PYTHONPATH").isEmpty()) pyPaths << env.value("PYTHONPATH");

        env.insert("PATH", extraPaths.join(";") + ";" + env.value("PATH"));
        env.insert("PYTHONPATH", pyPaths.join(";"));
        env.insert("PYTHONUTF8", "1");
        env.insert("PYTHONIOENCODING", "utf-8");
        env.insert("PYTHONUNBUFFERED", "1");
        return env;
    }

    QString usbdkMsiPath() const {
        for (const QString &base : {envDir(), appDir()}) {
            QDir d(base + "/Runtime/drivers");
            QStringList msis = d.entryList(QStringList() << "*UsbDk*.msi", QDir::Files);
            if (!msis.isEmpty()) return d.absoluteFilePath(msis.first());
        }
        return QString();
    }

    // ضمان تفعيل مسارات المحركات داخل Python Embeddable (python312._pth + sitecustomize.py)
    void ensurePythonSiteReady() const {
        QString pyDir = QFileInfo(pythonExe()).absolutePath();
        if (!QDir(pyDir).exists()) return;

        // 1. تحديث أي ملف python*._pth بجانب python.exe
        QDir d(pyDir);
        QStringList pthFiles = d.entryList(QStringList() << "python*._pth", QDir::Files);
        for (const QString &pf : pthFiles) {
            QString fullPth = d.absoluteFilePath(pf);
            QFile f(fullPth);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QString content = QString::fromUtf8(f.readAll());
                f.close();
                bool changed = false;
                if (content.contains("#import site")) {
                    content.replace("#import site", "import site");
                    changed = true;
                }
                const QStringList requiredEntries = {
                    ".",
                    "Lib\\site-packages",
                    "..\\..\\Engines\\mtkclient",
                    "..\\..\\Engines\\edl",
                    "..\\..\\Engines\\payload_dumper"
                };
                for (const QString &entry : requiredEntries) {
                    if (!content.contains(entry, Qt::CaseInsensitive)) {
                        content.prepend(entry + "\r\n");
                        changed = true;
                    }
                }
                if (changed && f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
                    f.write(content.toUtf8());
                    f.close();
                }
            }
        }

        // 2. إنشاء sitecustomize.py بمسار نسبي داخل Lib/site-packages ليبقى صالحاً عند نقل مجلد البيئات
        QString spDir = pyDir + "/Lib/site-packages";
        if (QDir(spDir).exists()) {
            QFile sc(spDir + "/sitecustomize.py");
            if (!sc.exists() && sc.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QString code =
                    "import os, sys\n"
                    "_base = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..', '..'))\n"
                    "for _sub in ('Engines/mtkclient', 'Engines/edl', 'Engines/payload_dumper'):\n"
                    "    _p = os.path.normpath(os.path.join(_base, _sub))\n"
                    "    if os.path.isdir(_p) and _p not in sys.path:\n"
                    "        sys.path.insert(0, _p)\n";
                sc.write(code.toUtf8());
                sc.close();
            }
        }
    }

    // مطابقة لودر Qualcomm تلقائياً بالـ HW_ID و PK_HASH (أو الموديل) من loaders_index.json
    LoaderMatchResult findMatchingQualcommLoader(const QString &hwidRaw,
                                                 const QString &pkhash8Raw,
                                                 const QString &modelHint = QString()) const {
        LoaderMatchResult res;
        QString hwid = hwidRaw.trimmed().toLower();
        QString pk8 = pkhash8Raw.trimmed().toLower().left(16);
        QString model = modelHint.trimmed().toUpper();

        QFile f(loadersIndexJson());
        if (!f.open(QIODevice::ReadOnly)) return res;

        QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        if (!doc.isObject()) return res;

        QJsonArray loaders = doc.object().value("loaders").toArray();

        // 1. مطابقة تشفيرية دقيقة: HW_ID + PK_HASH[:8]
        if (!hwid.isEmpty() && !pk8.isEmpty()) {
            for (const QJsonValue &v : loaders) {
                QJsonObject o = v.toObject();
                if (o.value("hwid").toString().toLower() == hwid &&
                    o.value("pkhash8").toString().toLower() == pk8) {
                    return buildMatchFromJson(o, "مطابقة تشفيرية دقيقة 100% (HW_ID + PK_HASH)");
                }
            }
        }

        // 2. مطابقة عبر HW_ID فقط كخيار احتياطي
        if (!hwid.isEmpty()) {
            for (const QJsonValue &v : loaders) {
                QJsonObject o = v.toObject();
                if (o.value("hwid").toString().toLower() == hwid) {
                    return buildMatchFromJson(o, "مطابقة عبر HW_ID (يُنصح بالتحقق من PK_HASH)");
                }
            }
        }

        // 3. مطابقة مسبقة عبر كود الموديل (مثل PD1818 أو CPH...) في أوضاع ADB/Fastboot
        if (!model.isEmpty()) {
            for (const QJsonValue &v : loaders) {
                QJsonObject o = v.toObject();
                for (const QJsonValue &mv : o.value("models").toArray()) {
                    if (mv.toString().toUpper().contains(model)) {
                        return buildMatchFromJson(o, "ترشيح مسبق عبر الموديل (" + model + ")");
                    }
                }
            }
        }

        return res;
    }

    // فحص صحة جميع المكونات والبيئات
    QList<RuntimeItemStatus> collectHealthReport() const {
        QList<RuntimeItemStatus> list;

        auto probeExe = [&](const QString &name, const QString &cat, const QString &path, const QString &okNote, const QString &missNote) {
            bool ok = QFile::exists(path) || !QStandardPaths::findExecutable(path).isEmpty();
            list.append({name, cat, path, ok, ok ? okNote : missNote});
        };

        auto probeFile = [&](const QString &name, const QString &cat, const QString &path, const QString &okNote, const QString &missNote) {
            bool ok = !path.isEmpty() && QFile::exists(path);
            list.append({name, cat, ok ? path : "(غير متوفر)", ok, ok ? okNote : missNote});
        };

        probeExe("Python 3 Runtime", "بيئة تشغيل", pythonExe(),
                 "جاهز لتشغيل mtkclient و payload_dumper و edl",
                 "يرجى ربط مجلد حزمة البيئات (LabPack) أو تثبيت Python");

        probeExe("Java JRE Runtime", "بيئة تشغيل", javaExe(),
                 "جاهز لتشغيل abe.jar لفك ملفات .ab المشفرة",
                 "يرجى ربط مجلد حزمة البيئات (LabPack) أو تثبيت Java");

        probeExe("ADB / Fastboot", "أداة أصلية", adbExe(),
                 "أدوات Android Platform-Tools جاهزة",
                 "مفقود من Binaries/platform-tools");

        probeFile("UAD-NG CLI (Rust)", "أداة أصلية", uadCliExe(),
                  "جاهز لتنظيف وإدارة حزم الأندرويد",
                  "غير متوفر في Binaries/uad-cli.exe");

        probeFile("Android Backup Extractor (abe.jar)", "أداة Java", abeJar(),
                  "جاهز لفك وحزم نسخ .ab المحمية بكلمة مرور",
                  "غير متوفر في Binaries/abe.jar");

        probeFile("MTKClient Engine (mtk.py)", "محرك معالجات", mtkScript(),
                  "محرك MediaTek BROM/Preloader الكامل جاهز",
                  "ضع مجلد mtkclient داخل Engines/mtkclient");

        probeFile("Payload Dumper", "محرك رومات", payloadDumperScript(),
                  "مستخرج payload.bin (الكامل والتراكمي) جاهز",
                  "ضع payload_dumper داخل Engines/payload_dumper");

        probeFile("Qualcomm EDL Engine", "محرك معالجات", edlScript(),
                  "محرك Sahara/Firehose جاهز لوضع 9008",
                  "اختياري: ضع bkerler/edl داخل Engines/edl");

        probeFile("قاعدة حزم UAD (uad_lists.json)", "قاعدة بيانات", uadListsJson(),
                  QString("جاهز (%1 كيلوبايت)").arg(QFileInfo(uadListsJson()).size() / 1024),
                  "انسخ uad_lists.json إلى DataFiles/");

        int loaderCount = countIndexedLoaders();
        bool idxOk = QFile::exists(loadersIndexJson());
        list.append({
            "فهرس لودرات كوالكوم (loaders_index.json)",
            "قاعدة بيانات",
            idxOk ? loadersIndexJson() : "(غير مفهرس بعد)",
            idxOk && loaderCount > 0,
            idxOk ? QString("يحتوي على %1 لودر مفهرس جاهز للمطابقة التلقائية").arg(loaderCount)
                  : "اضغط (فهرسة مجلد اللودرات) لتوليد الفهرس"
        });

        bool usbdkInstalled = checkWindowsServiceExists("UsbDk");
        list.append({
            "تعريف UsbDk (مهم لوضع MTK BROM)",
            "تعريف ويندوز",
            "Windows Kernel Service: UsbDk",
            usbdkInstalled,
            usbdkInstalled ? "مثبت ونشط على النظام" : "غير مثبت — مطلوب لتجاوز تعارض تعريفات MTK BROM"
        });

        return list;
    }

private:
    LabRuntimeManager() = default;

    LoaderMatchResult buildMatchFromJson(const QJsonObject &o, const QString &reason) const {
        LoaderMatchResult r;
        r.found = true;
        r.filename = o.value("filename").toString();
        r.downloadUrl = o.value("download_url").toString();
        r.vendor = o.value("vendor").toString();
        r.memory = o.value("memory").toString();
        r.matchReason = reason;

        QString candidateLocal = qualcommLoadersDir() + "/" + o.value("relative_path").toString();
        if (QFile::exists(candidateLocal)) {
            r.localPath = candidateLocal;
        }
        return r;
    }

    int countIndexedLoaders() const {
        QFile f(loadersIndexJson());
        if (!f.open(QIODevice::ReadOnly)) return 0;
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        return doc.object().value("total_loaders").toInt(0);
    }

    bool checkWindowsServiceExists(const QString &serviceName) const {
        QProcess p;
        p.start("sc", {"query", serviceName});
        p.waitForFinished(2000);
        return p.exitCode() == 0;
    }
};

// ============================================================================
// واجهة تبويب: مركز البيئات والمحركات وفهرسة اللودرات (يدعم النظام الهجين)
// ============================================================================
class RuntimeCenterPage : public QWidget {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    explicit RuntimeCenterPage(LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)) {
        LabRuntimeManager::instance().ensureWorkspaces();
        buildUi();
        refreshStatusTable();
    }

private:
    LogCallback m_logger;
    QTableWidget *statusTable = nullptr;
    QLabel *summaryBanner = nullptr;
    QLineEdit *m_envRootEdit = nullptr;
    QLabel *m_envModeLbl = nullptr;

    void logMsg(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[Lab-Runtime] " + msg, level);
    }

    void buildUi() {
        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);

        QFrame *card = new QFrame(this);
        card->setObjectName("Card");
        QVBoxLayout *layout = new QVBoxLayout(card);
        layout->setContentsMargins(20, 16, 20, 16);
        layout->setSpacing(12);

        QHBoxLayout *headerRow = new QHBoxLayout();
        QLabel *title = new QLabel("⚙️ مركز البيئات والمحركات المتقدمة وفهرسة اللودرات (Lab Runtime Hub)", card);
        title->setStyleSheet("font-size: 16px; font-weight: bold; color: #E3E3E3;");

        QPushButton *rescanBtn = new QPushButton("🔄 إعادة الفحص", card);
        rescanBtn->setProperty("class", "SecondaryBtn");
        connect(rescanBtn, &QPushButton::clicked, this, [this]() { refreshStatusTable(); });

        headerRow->addWidget(title);
        headerRow->addStretch();
        headerRow->addWidget(rescanBtn);
        layout->addLayout(headerRow);

        // بطاقة النظام الهجين: ربط مجلد البيئات الخارجي الثابت أو استيراد حزمة LabPack (.7z / .zip)
        QFrame *envCard = new QFrame(card);
        envCard->setObjectName("StatCard");
        QVBoxLayout *envLay = new QVBoxLayout(envCard);
        envLay->setContentsMargins(14, 12, 14, 12);
        envLay->setSpacing(8);

        m_envModeLbl = new QLabel(LabRuntimeManager::instance().envModeDescription(), envCard);
        m_envModeLbl->setStyleSheet("font-weight: bold; font-size: 13px; color: #A8C7FA;");
        envLay->addWidget(m_envModeLbl);

        QHBoxLayout *envRow = new QHBoxLayout();
        m_envRootEdit = new QLineEdit(QDir::toNativeSeparators(LabRuntimeManager::instance().envDir()), envCard);
        m_envRootEdit->setReadOnly(true);

        QPushButton *pickEnvBtn = new QPushButton("📂 اختيار مجلد البيئات", envCard);
        pickEnvBtn->setProperty("class", "ActionBtn");
        connect(pickEnvBtn, &QPushButton::clicked, this, [this]() {
            QString dir = QFileDialog::getExistingDirectory(
                this, "اختر مجلد حزمة البيئات (مثل C:\\AbdullahTool_Env)", m_envRootEdit->text());
            if (dir.isEmpty()) return;
            LabRuntimeManager::instance().setCustomEnvDir(dir);
            m_envRootEdit->setText(QDir::toNativeSeparators(LabRuntimeManager::instance().envDir()));
            m_envModeLbl->setText(LabRuntimeManager::instance().envModeDescription());
            logMsg("تم ربط مجلد البيئات الخارجي: " + m_envRootEdit->text(), "SUCCESS");
            refreshStatusTable();
        });

        QPushButton *importPackBtn = new QPushButton("📦 استيراد حزمة (.7z / .zip)", envCard);
        importPackBtn->setProperty("class", "SecondaryBtn");
        connect(importPackBtn, &QPushButton::clicked, this, [this]() {
            QString pack = QFileDialog::getOpenFileName(
                this, "اختر ملف حزمة البيئات (AbdullahTool-LabPack-Env.7z)", "",
                "LabPack Archive (*.7z *.zip);;All Files (*.*)");
            if (pack.isEmpty()) return;

            QString targetDir = QFileDialog::getExistingDirectory(
                this, "اختر مجلد فك الحزمة الثابت (يُفضّل C:\\AbdullahTool_Env أو D:\\AbdullahTool_Env)",
                "C:/");
            if (targetDir.isEmpty()) return;
            if (!targetDir.endsWith("AbdullahTool_Env", Qt::CaseInsensitive)) {
                targetDir = QDir(targetDir).filePath("AbdullahTool_Env");
            }
            QDir().mkpath(targetDir);

            QString prog;
            QStringList args;
            if (pack.endsWith(".zip", Qt::CaseInsensitive)) {
                prog = "powershell";
                args = {"-NoProfile", "-Command",
                        QString("Expand-Archive -Path '%1' -DestinationPath '%2' -Force")
                            .arg(QDir::toNativeSeparators(pack).replace("'", "''"),
                                 QDir::toNativeSeparators(targetDir).replace("'", "''"))};
            } else {
                QString sevenZip;
                QStringList zCands = {
                    "C:/Program Files/7-Zip/7z.exe",
                    "C:/Program Files (x86)/7-Zip/7z.exe",
                    LabRuntimeManager::instance().appDir() + "/7z.exe",
                    LabRuntimeManager::instance().envDir() + "/Binaries/7z.exe"
                };
                for (const QString &zc : zCands) {
                    if (QFile::exists(zc)) { sevenZip = zc; break; }
                }
                if (sevenZip.isEmpty()) sevenZip = QStandardPaths::findExecutable("7z");
                if (sevenZip.isEmpty()) {
                    QMessageBox::warning(this, "برنامج 7-Zip غير مثبت",
                        "لم يتم العثور على 7z.exe على النظام.\nفك ملف .7z يدوياً ببرنامج 7-Zip داخل:\n" +
                        QDir::toNativeSeparators(targetDir) + "\nثم اضغط (اختيار مجلد البيئات).");
                    return;
                }
                prog = sevenZip;
                args = {"x", pack, "-o" + QDir::toNativeSeparators(targetDir), "-y"};
            }

            m_envModeLbl->setText("⏳ جاري فك حزمة البيئات إلى: " + QDir::toNativeSeparators(targetDir) + " ...");
            logMsg("جاري استخراج حزمة البيئات إلى: " + targetDir, "INFO");

            QProcess *extProc = new QProcess(this);
            connect(extProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                    [this, extProc, targetDir](int code, QProcess::ExitStatus) {
                extProc->deleteLater();
                if (code == 0) {
                    LabRuntimeManager::instance().setCustomEnvDir(targetDir);
                    m_envRootEdit->setText(QDir::toNativeSeparators(LabRuntimeManager::instance().envDir()));
                    m_envModeLbl->setText(LabRuntimeManager::instance().envModeDescription());
                    refreshStatusTable();
                    logMsg("✔ اكتمل استيراد وربط حزمة البيئات بنجاح في: " + targetDir, "SUCCESS");
                    QMessageBox::information(this, "تم التجهيز بنجاح",
                        "✔ تم استيراد وربط حزمة البيئات في:\n" + QDir::toNativeSeparators(targetDir));
                } else {
                    m_envModeLbl->setText("✖ تعذر فك الأرشيف تلقائياً — فكّه بـ 7-Zip في المجلد ثم اختره بزر (اختيار مجلد البيئات).");
                    logMsg("فشل استخراج حزمة البيئات برمز: " + QString::number(code), "ERROR");
                }
            });
            extProc->start(prog, args);
        });

        QPushButton *autoEnvBtn = new QPushButton("🔄 تلقائي", envCard);
        autoEnvBtn->setProperty("class", "SecondaryBtn");
        connect(autoEnvBtn, &QPushButton::clicked, this, [this]() {
            LabRuntimeManager::instance().resetToAutoEnvDir();
            m_envRootEdit->setText(QDir::toNativeSeparators(LabRuntimeManager::instance().envDir()));
            m_envModeLbl->setText(LabRuntimeManager::instance().envModeDescription());
            refreshStatusTable();
        });

        QPushButton *openEnvBtn = new QPushButton("📁 فتح", envCard);
        openEnvBtn->setProperty("class", "SecondaryBtn");
        connect(openEnvBtn, &QPushButton::clicked, this, []() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(LabRuntimeManager::instance().envDir()));
        });

        envRow->addWidget(new QLabel("مجلد البيئات:", envCard));
        envRow->addWidget(m_envRootEdit, 1);
        envRow->addWidget(pickEnvBtn);
        envRow->addWidget(importPackBtn);
        envRow->addWidget(autoEnvBtn);
        envRow->addWidget(openEnvBtn);
        envLay->addLayout(envRow);
        layout->addWidget(envCard);

        summaryBanner = new QLabel("● جاري فحص حالة البيئات والمحركات...", card);
        summaryBanner->setStyleSheet("background-color: #131314; color: #A8C7FA; border: 1px solid #282A2C; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        layout->addWidget(summaryBanner);

        // جدول حالة المكونات
        statusTable = new QTableWidget(card);
        statusTable->setColumnCount(4);
        statusTable->setHorizontalHeaderLabels({"المكوّن / المحرك", "التصنيف", "الحالة", "الملاحظات والمسار"});
        statusTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        statusTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        statusTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        statusTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        statusTable->verticalHeader()->setVisible(false);
        statusTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        statusTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        statusTable->setStyleSheet(R"CSS(
            QTableWidget {
                background-color: #131314;
                color: #E3E3E3;
                border: 1px solid #282A2C;
                border-radius: 10px;
                gridline-color: #282A2C;
                font-size: 12px;
            }
            QHeaderView::section {
                background-color: #1E1F20;
                color: #A8C7FA;
                padding: 7px;
                border: none;
                border-bottom: 1px solid #333537;
                font-weight: bold;
            }
        )CSS");
        layout->addWidget(statusTable, 1);

        // صف أزرار الإدارة السريعة
        QHBoxLayout *actionsRow1 = new QHBoxLayout();

        QPushButton *indexLoadersBtn = new QPushButton("🗂️ فهرسة مجلد اللودرات (loaders_index.json)", card);
        indexLoadersBtn->setProperty("class", "ActionBtn");
        connect(indexLoadersBtn, &QPushButton::clicked, this, [this]() { runLoaderIndexer(); });

        QPushButton *installPyDepsBtn = new QPushButton("🐍 تثبيت/تحديث مكتبات Python للمحركات", card);
        installPyDepsBtn->setProperty("class", "SecondaryBtn");
        connect(installPyDepsBtn, &QPushButton::clicked, this, [this]() { installPythonDependencies(); });

        QPushButton *mtkInstallerBtn = new QPushButton("🔧 تشغيل معالج تعريفات MTK / UsbDk", card);
        mtkInstallerBtn->setProperty("class", "SecondaryBtn");
        connect(mtkInstallerBtn, &QPushButton::clicked, this, [this]() { launchMtkDriverInstaller(); });

        QPushButton *openWorkspacesBtn = new QPushButton("📂 مجلد Workspaces", card);
        openWorkspacesBtn->setProperty("class", "SecondaryBtn");
        connect(openWorkspacesBtn, &QPushButton::clicked, this, []() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(LabRuntimeManager::instance().workspacesDir()));
        });

        QPushButton *openDataBtn = new QPushButton("📂 مجلد DataFiles", card);
        openDataBtn->setProperty("class", "SecondaryBtn");
        connect(openDataBtn, &QPushButton::clicked, this, []() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(LabRuntimeManager::instance().envDir() + "/DataFiles"));
        });

        actionsRow1->addWidget(indexLoadersBtn);
        actionsRow1->addWidget(installPyDepsBtn);
        actionsRow1->addWidget(mtkInstallerBtn);
        actionsRow1->addStretch();
        actionsRow1->addWidget(openDataBtn);
        actionsRow1->addWidget(openWorkspacesBtn);
        layout->addLayout(actionsRow1);

        outer->addWidget(card);
    }

    void refreshStatusTable() {
        auto report = LabRuntimeManager::instance().collectHealthReport();
        statusTable->setRowCount(report.size());

        int readyCount = 0;
        for (int i = 0; i < report.size(); ++i) {
            const auto &item = report[i];
            if (item.available) readyCount++;

            statusTable->setItem(i, 0, new QTableWidgetItem(item.name));
            statusTable->setItem(i, 1, new QTableWidgetItem(item.category));

            QTableWidgetItem *stItem = new QTableWidgetItem(item.available ? "✔ جاهز" : "⚠ غير مكتمل");
            stItem->setForeground(item.available ? QColor("#6DD58C") : QColor("#FCD34D"));
            statusTable->setItem(i, 2, stItem);

            statusTable->setItem(i, 3, new QTableWidgetItem(item.note + " | " + item.resolvedPath));
        }

        summaryBanner->setText(QString("● جاهزية المختبر الشخصي: %1 من أصل %2 مكوّن جاهز للعمل الفوري.")
                                   .arg(readyCount)
                                   .arg(report.size()));
        summaryBanner->setStyleSheet(readyCount == report.size()
            ? "background-color: #0F5223; color: #6DD58C; border-radius: 8px; padding: 8px 14px; font-weight: bold;"
            : "background-color: #1E1F20; color: #FCD34D; border: 1px solid #333537; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
    }

    void runLoaderIndexer() {
        auto &rm = LabRuntimeManager::instance();
        QString script = rm.loaderIndexerScript();
        if (script.isEmpty()) {
            QMessageBox::warning(this, "سكربت مفقود", "لم يتم العثور على scripts/build_loaders_index.py في مجلد البيئات.");
            return;
        }

        QString chosenDir = QFileDialog::getExistingDirectory(this, "اختر مجلد ملفات لودر كوالكوم لفهرستها", rm.qualcommLoadersDir());
        if (chosenDir.isEmpty()) return;

        logMsg("بدء فهرسة ملفات اللودر في: " + chosenDir, "INFO");
        QProcess *p = new QProcess(this);
        p->setProcessEnvironment(rm.buildEnhancedEnvironment());
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [=](int code, QProcess::ExitStatus) {
            QString out = QString::fromUtf8(p->readAllStandardOutput() + p->readAllStandardError()).trimmed();
            logMsg(out, code == 0 ? "SUCCESS" : "ERROR");
            p->deleteLater();
            refreshStatusTable();
        });
        p->start(rm.pythonExe(), {script, "--dir", chosenDir, "--out", rm.loadersIndexJson()});
    }

    void installPythonDependencies() {
        auto &rm = LabRuntimeManager::instance();
        QString py = rm.pythonExe();
        logMsg("جاري تثبيت وتحديث حزم Python الأساسية للمحركات (pyusb, pycryptodome, protobuf, pyserial, colorama, bsdiff4, fusepy)...", "INFO");

        rm.ensurePythonSiteReady();
        QStringList args = {
            "-m", "pip", "install", "--no-warn-script-location", "--prefer-binary", "--no-build-isolation", "--upgrade",
            "setuptools", "wheel", "colorama", "pyusb", "libusb-package", "pycryptodome", "pycryptodomex",
            "pyserial", "protobuf", "bsdiff4", "lz4", "zstandard", "fusepy", "mock", "requests"
        };

        QProcess *p = new QProcess(this);
        p->setProcessEnvironment(rm.buildEnhancedEnvironment());
        connect(p, &QProcess::readyReadStandardOutput, this, [=]() {
            QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
            if (!out.isEmpty()) logMsg(out.left(300), "OUTPUT");
        });
        connect(p, &QProcess::readyReadStandardError, this, [=]() {
            QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
            if (!err.isEmpty()) logMsg(err.left(300), "WARN");
        });
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [=](int code, QProcess::ExitStatus) {
            logMsg(code == 0 ? "✔ اكتمل تثبيت حزم Python بنجاح!" : "⚠ انتهى pip برمز: " + QString::number(code),
                   code == 0 ? "SUCCESS" : "WARN");
            p->deleteLater();
            refreshStatusTable();
        });
        p->start(py, args);
    }

    void launchMtkDriverInstaller() {
        auto &rm = LabRuntimeManager::instance();
        QString instScript = rm.mtkInstallerScript();
        if (!instScript.isEmpty()) {
            logMsg("تشغيل معالج تعريفات MTKClient / UsbDk...", "INFO");
            QProcess::startDetached(rm.pythonExe(), {instScript});
        } else {
            QDesktopServices::openUrl(QUrl::fromLocalFile(rm.envDir() + "/Runtime/drivers"));
            logMsg("تم فتح مجلد Runtime/drivers — ضع حزمة UsbDk MSI أو سكربت mtkclient_installer.py بداخله.", "INFO");
        }
    }
};
