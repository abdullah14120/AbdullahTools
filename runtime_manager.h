#pragma once

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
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

    // إنشاء هيكل مجلدات العمل وملفات القواعد الافتراضية تلقائياً عند التشغيل
    void ensureWorkspaces() const {
        const QString root = appDir();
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
            appDir() + "/Runtime/python/python.exe",
            appDir() + "/Runtime/venv/Scripts/python.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        QString sysPy = QStandardPaths::findExecutable("python");
        return sysPy.isEmpty() ? "python" : sysPy;
    }

    QString javaExe() const {
        QString bundled = appDir() + "/Runtime/jre/bin/java.exe";
        if (QFile::exists(bundled)) return bundled;
        QString sysJava = QStandardPaths::findExecutable("java");
        return sysJava.isEmpty() ? "java" : sysJava;
    }

    QString adbExe() const {
        QStringList cands = {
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
            appDir() + "/Binaries/platform-tools/fastboot.exe",
            appDir() + "/platform-tools/fastboot.exe",
            appDir() + "/frp_vivo/fastboot.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return "fastboot";
    }

    QString uadCliExe() const {
        QString p = appDir() + "/Binaries/uad-cli.exe";
        return QFile::exists(p) ? p : QString();
    }

    QString abeJar() const {
        QString p = appDir() + "/Binaries/abe.jar";
        return QFile::exists(p) ? p : QString();
    }

    QString devconExe() const {
        QStringList cands = {
            appDir() + "/Binaries/devcon-x64.exe",
            appDir() + "/devcon-x64.exe"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString mtkScript() const {
        QString p = appDir() + "/Engines/mtkclient/mtk.py";
        return QFile::exists(p) ? p : QString();
    }

    QString mtkGuiScript() const {
        QString p = appDir() + "/Engines/mtkclient/mtk_gui.py";
        return QFile::exists(p) ? p : QString();
    }

    QString mtkInstallerScript() const {
        QString p = appDir() + "/Engines/mtkclient_installer/mtkclient_installer.py";
        return QFile::exists(p) ? p : QString();
    }

    QString edlScript() const {
        QStringList cands = {
            appDir() + "/Engines/edl/edl.py",
            appDir() + "/Engines/edl/edl"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString payloadDumperScript() const {
        QString p = appDir() + "/Engines/payload_dumper/payload_dumper.py";
        return QFile::exists(p) ? p : QString();
    }

    QString loaderIndexerScript() const {
        QStringList cands = {
            appDir() + "/scripts/build_loaders_index.py",
            appDir() + "/Engines/build_loaders_index.py"
        };
        for (const QString &p : cands) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    QString uadListsJson() const { return appDir() + "/DataFiles/uad_lists.json"; }
    QString loadersIndexJson() const { return appDir() + "/DataFiles/loaders_index.json"; }
    QString playbooksJson() const { return appDir() + "/DataFiles/ai_playbooks.json"; }
    QString qualcommLoadersDir() const { return appDir() + "/DataFiles/Qualcomm_Loaders"; }
    QString workspacesDir() const { return appDir() + "/Workspaces"; }

    // تجهيز بيئة تنفيذ موحدة تضع جميع البيئات المعزولة في مقدمة PATH
    QProcessEnvironment buildEnhancedEnvironment() const {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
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
        extraPaths << QDir::toNativeSeparators(appDir() + "/Binaries");
        extraPaths << QDir::toNativeSeparators(QFileInfo(adbExe()).absolutePath());

        QStringList pyPaths = {
            QDir::toNativeSeparators(appDir() + "/Engines/mtkclient"),
            QDir::toNativeSeparators(appDir() + "/Engines/edl"),
            QDir::toNativeSeparators(appDir() + "/Engines/payload_dumper")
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
        QDir d(appDir() + "/Runtime/drivers");
        QStringList msis = d.entryList(QStringList() << "*UsbDk*.msi", QDir::Files);
        if (!msis.isEmpty()) return d.absoluteFilePath(msis.first());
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

        // 2. إنشاء sitecustomize.py داخل Lib/site-packages
        QString spDir = pyDir + "/Lib/site-packages";
        if (QDir(spDir).exists()) {
            QFile sc(spDir + "/sitecustomize.py");
            if (!sc.exists() && sc.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QString code = QString(
                    "import os, sys\n"
                    "for p in [r'%1', r'%2', r'%3']:\n"
                    "    if os.path.isdir(p) and p not in sys.path:\n"
                    "        sys.path.insert(0, p)\n"
                ).arg(QDir::toNativeSeparators(appDir() + "/Engines/mtkclient"),
                      QDir::toNativeSeparators(appDir() + "/Engines/edl"),
                      QDir::toNativeSeparators(appDir() + "/Engines/payload_dumper"));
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
                 "يرجى وضع بيئة Python في Runtime/python أو تثبيتها");

        probeExe("Java JRE Runtime", "بيئة تشغيل", javaExe(),
                 "جاهز لتشغيل abe.jar لفك ملفات .ab المشفرة",
                 "يرجى وضع JRE في Runtime/jre أو تثبيت Java");

        probeExe("ADB / Fastboot", "أداة أصلية", adbExe(),
                 "أدوات Android Platform-Tools جاهزة",
                 "مفقود من Binaries/platform-tools");

        probeFile("UAD-NG CLI (Rust)", "أداة أصلية", uadCliExe(),
                  "جاهز لتنظيف وإدارة حزم الأندرويد",
                  "غير مبني بعد في Binaries/uad-cli.exe");

        probeFile("Android Backup Extractor (abe.jar)", "أداة Java", abeJar(),
                  "جاهز لفك وحزم نسخ .ab المحمية بكلمة مرور",
                  "غير مبني بعد في Binaries/abe.jar");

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

        // فحص وجود خدمة UsbDk على ويندوز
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
// واجهة تبويب: مركز البيئات والمحركات وفهرسة اللودرات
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
            QDesktopServices::openUrl(QUrl::fromLocalFile(LabRuntimeManager::instance().appDir() + "/DataFiles"));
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
            QMessageBox::warning(this, "سكربت مفقود", "لم يتم العثور على scripts/build_loaders_index.py بجانب الأداة.");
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
        logMsg("جاري تثبيت وتحديث حزم Python الأساسية للمحركات (pyusb, pycryptodome, protobuf, pyserial, colorama, bsdiff4)...", "INFO");

rm.ensurePythonSiteReady();
        QStringList args = {
            "-m", "pip", "install", "--upgrade",
            "colorama", "pyusb", "libusb-package", "pycryptodome", "pycryptodomex",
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
            QDesktopServices::openUrl(QUrl::fromLocalFile(rm.appDir() + "/Runtime/drivers"));
            logMsg("تم فتح مجلد Runtime/drivers — ضع حزمة UsbDk MSI أو سكربت mtkclient_installer.py بداخله.", "INFO");
        }
    }
};
