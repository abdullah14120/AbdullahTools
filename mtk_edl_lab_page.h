#pragma once

#include "runtime_manager.h"

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QTabWidget>
#include <QLabel>
#include <QLineEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QDesktopServices>
#include <QUrl>
#include <QProcess>
#include <QSettings>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QSet>
#include <atomic>
#include <cstdint>
#include <thread>
#include <functional>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// ============================================================================
// محرك الفحص المسبق ومثبّت منفذ MTK BROM الذكي (Pre-Flight + Zero-Latency Hold)
// ============================================================================
class MtkBromGuardPanel : public QFrame {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;
    using ExtraArgsProvider = std::function<QStringList()>;
    using SimpleCallback = std::function<void()>;

    struct PreflightReport {
        bool ready = false;
        bool mtkScriptOk = false;
        bool libusbBackendOk = false;
        bool usbdkServiceOk = false;
        bool libusbFilterOk = false;
        QStringList missingModules;
        QString summary;
    };

    explicit MtkBromGuardPanel(LogCallback logger, QWidget *parent = nullptr)
        : QFrame(parent), m_logger(std::move(logger)) {
        setObjectName("StatCard");
        buildUi();
        startComRadar();
        QTimer::singleShot(400, this, [this]() { runPreFlightCheckAsync(false); });
    }

    ~MtkBromGuardPanel() override {
        stopHoldProcess();
        if (m_fixProc && m_fixProc->state() != QProcess::NotRunning) {
            m_fixProc->kill();
            m_fixProc->waitForFinished(1000);
        }
    }

    // ربط خيارات Preloader / DA / --crash من تبويب MTK بمحرك الالتقاط
    void setExtraArgsProvider(ExtraArgsProvider provider) {
        m_extraArgsProvider = std::move(provider);
    }

    // استدعاء اختياري لإعادة تسخين الخادم الخلفي بعد إصلاح مكتبات Python
    void setOnEnvFixedCallback(SimpleCallback cb) {
        m_onEnvFixed = std::move(cb);
    }

    void triggerRecheck(bool verboseLog = false) {
        runPreFlightCheckAsync(verboseLog);
    }

    // استدعاؤها قبل أي أمر سحب boot أو تفليش للتأكد من اكتمال البيئة (إرجاع false يوقف الأمر فوراً)
    bool ensureEnvironmentReadySync() {
        PreflightReport rep = runPreFlightCheckSync();
        applyReportToUi(rep);
        if (rep.ready) return true;

        QString details = "تعذر بدء عملية BROM لوجود نواقص في البيئة:\n\n" + rep.summary +
                          "\n\nهل تريد تشغيل (الإصلاح التلقائي للنواقص) الآن؟";
        auto ans = QMessageBox::warning(this, "فحص الجاهزية المسبق (MTK BROM)",
                                        details, QMessageBox::Yes | QMessageBox::No);
        if (ans == QMessageBox::Yes) {
            autoFixMissingDependencies();
        }
        return false;
    }

    void stopHoldProcess() {
        ++m_nativeSessionId;
        m_cancelNativeCatch.store(true);
        if (m_nativeThread.joinable()) {
            m_nativeThread.join();
        }
        if (m_holdProc) {
            if (m_holdProc->state() != QProcess::NotRunning) {
                m_holdProc->kill();
                m_holdProc->waitForFinished(1200);
            }
            m_holdProc->deleteLater();
            m_holdProc = nullptr;
        }
        if (m_holdBtn) m_holdBtn->setEnabled(true);
        if (m_nativeCatchBtn) m_nativeCatchBtn->setEnabled(true);
        if (m_stopHoldBtn) m_stopHoldBtn->setEnabled(false);
    }

    bool isBromHeld() const { return m_bromHeld; }

private:
    LogCallback m_logger;
    ExtraArgsProvider m_extraArgsProvider;
    SimpleCallback m_onEnvFixed;
    QLabel      *m_statusBanner   = nullptr;
    QLabel      *m_radarLabel     = nullptr;
    QPushButton *m_checkBtn       = nullptr;
    QPushButton *m_fixBtn         = nullptr;
    QPushButton *m_holdBtn        = nullptr;
    QPushButton *m_nativeCatchBtn = nullptr;
    QPushButton *m_stopHoldBtn    = nullptr;

    QProcess    *m_holdProc       = nullptr;
    QProcess    *m_fixProc        = nullptr;
    std::thread  m_nativeThread;
    std::atomic<uint64_t> m_nativeSessionId{0};
    std::atomic<bool> m_cancelNativeCatch{false};
    QTimer      *m_comTimer       = nullptr;
    QStringList  m_lastComPorts;
    bool         m_bromHeld       = false;
    PreflightReport m_lastReport;

    void logMsg(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[BROM-Guard] " + msg, level);
    }

    void buildUi() {
        QVBoxLayout *root = new QVBoxLayout(this);
        root->setContentsMargins(14, 10, 14, 10);
        root->setSpacing(8);

        QHBoxLayout *topRow = new QHBoxLayout();
        QLabel *title = new QLabel("🛡️ حارس ومثبّت منفذ MediaTek BROM الذكي (Pre-Flight & Zero-Latency Hold)", this);
        title->setStyleSheet("font-weight: bold; font-size: 13px; color: #A8C7FA;");

        m_radarLabel = new QLabel("📡 رادار المنافذ: بانتظار توصيل جهاز...", this);
        m_radarLabel->setStyleSheet("color: #9BA3B0; font-size: 11px; font-weight: bold;");

        topRow->addWidget(title);
        topRow->addStretch();
        topRow->addWidget(m_radarLabel);
        root->addLayout(topRow);

        m_statusBanner = new QLabel("● جاري فحص مكتبات Python وتعريفات USB (UsbDk / libusb)...", this);
        m_statusBanner->setWordWrap(true);
        m_statusBanner->setStyleSheet(
            "background-color: #131314; color: #FCD34D; border: 1px solid #333537; "
            "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
        root->addWidget(m_statusBanner);

        QHBoxLayout *btnRow = new QHBoxLayout();
        btnRow->setSpacing(8);

        m_checkBtn = new QPushButton("🩺 فحص الجاهزية الآن", this);
        m_checkBtn->setProperty("class", "SecondaryBtn");
        connect(m_checkBtn, &QPushButton::clicked, this, [this]() { runPreFlightCheckAsync(true); });

        m_fixBtn = new QPushButton("🔧 إصلاح النواقص تلقائياً", this);
        m_fixBtn->setProperty("class", "SecondaryBtn");
        connect(m_fixBtn, &QPushButton::clicked, this, [this]() { autoFixMissingDependencies(); });

        m_nativeCatchBtn = new QPushButton("⚡ مصافحة C++ فورية (4 بايت + WDT Off)", this);
        m_nativeCatchBtn->setProperty("class", "ActionBtn");
        connect(m_nativeCatchBtn, &QPushButton::clicked, this, [this]() { startNativeCppBromCatcher(); });

        m_holdBtn = new QPushButton("🔒 تثبيت وتجاوز الحماية (mtk payload)", this);
        m_holdBtn->setProperty("class", "SecondaryBtn");
        connect(m_holdBtn, &QPushButton::clicked, this, [this]() { startBromHoldCapture(); });

        m_stopHoldBtn = new QPushButton("⏹ إيقاف", this);
        m_stopHoldBtn->setProperty("class", "DangerBtn");
        m_stopHoldBtn->setEnabled(false);
        connect(m_stopHoldBtn, &QPushButton::clicked, this, [this]() { stopHoldProcess(); });

        btnRow->addWidget(m_checkBtn);
        btnRow->addWidget(m_fixBtn);
        btnRow->addWidget(m_nativeCatchBtn, 1);
        btnRow->addWidget(m_holdBtn);
        btnRow->addWidget(m_stopHoldBtn);
        root->addLayout(btnRow);
    }

    static QString pythonDiagnosticScript() {
        return R"PY(
import json, importlib, os, sys
mods = ["usb.core", "usb.backend.libusb1", "Cryptodome", "colorama", "serial", "lz4"]
missing = []
for m in mods:
    try:
        importlib.import_module(m)
    except Exception:
        missing.append(m.split(".")[0])

libusb_ok = False
libusb_err = ""
try:
    import usb.backend.libusb1 as l1
    py_dir = os.path.dirname(sys.executable)
    dll_cand = os.path.join(py_dir, "libusb-1.0.dll")
    backend = l1.get_backend(find_library=lambda x: dll_cand if os.path.exists(dll_cand) else None)
    if backend is None:
        backend = l1.get_backend()
    libusb_ok = backend is not None
except Exception as e:
    libusb_err = str(e)

print(json.dumps({
    "missing": sorted(list(set(missing))),
    "libusb_ok": libusb_ok,
    "libusb_err": libusb_err,
    "python": sys.executable
}))
)PY";
    }

    static bool checkWindowsServiceRunningOrInstalled(const QString &svcName) {
        QProcess p;
        p.start("sc", {"query", svcName});
        p.waitForFinished(1800);
        return p.exitCode() == 0;
    }

    PreflightReport parseDiagnosticOutput(const QString &stdoutText) const {
        auto &rm = LabRuntimeManager::instance();
        PreflightReport rep;
        rep.mtkScriptOk    = !rm.mtkScript().isEmpty() && QFile::exists(rm.mtkScript());
        rep.usbdkServiceOk = checkWindowsServiceRunningOrInstalled("UsbDk");
        rep.libusbFilterOk = checkWindowsServiceRunningOrInstalled("libusb0");

        QJsonObject obj;
        for (const QString &line : stdoutText.split('\n', Qt::SkipEmptyParts)) {
            QJsonDocument d = QJsonDocument::fromJson(line.trimmed().toUtf8());
            if (d.isObject()) { obj = d.object(); break; }
        }

        if (obj.isEmpty()) {
            rep.missingModules << "Python Runtime";
            rep.libusbBackendOk = false;
        } else {
            for (const QJsonValue &v : obj.value("missing").toArray()) {
                rep.missingModules << v.toString();
            }
            rep.libusbBackendOk = obj.value("libusb_ok").toBool(false);
        }

        QStringList issues;
        if (!rep.mtkScriptOk) issues << "• محرك mtkclient (Engines/mtkclient/mtk.py) غير موجود.";
        if (!rep.missingModules.isEmpty()) {
            issues << "• مكتبات Python ناقصة: " + rep.missingModules.join(", ");
        }
        if (!rep.libusbBackendOk) {
            issues << "• مكتبة libusb-1.0.dll غير محمّلة (سيفشل pyusb في رؤية الهاتف).";
        }
        if (!rep.usbdkServiceOk && !rep.libusbFilterOk) {
            issues << "• لا يوجد تعريف UsbDk أو فلتر libusb-win32 مثبّت (مطلوب لمنع فصل BROM بعد ثانيتين).";
        }

        rep.ready = issues.isEmpty();
        rep.summary = rep.ready
            ? "✔ جميع مكتبات Python و libusb-1.0.dll وتعريف UsbDk جاهزة 100% لالتقاط منفذ BROM بدون فصل."
            : issues.join("\n");
        return rep;
    }

    PreflightReport runPreFlightCheckSync() {
        auto &rm = LabRuntimeManager::instance();
        rm.ensurePythonSiteReady();

        QProcess p;
        p.setProcessEnvironment(rm.buildEnhancedEnvironment());
        p.start(rm.pythonExe(), {"-c", pythonDiagnosticScript()});
        p.waitForFinished(5000);
        return parseDiagnosticOutput(QString::fromUtf8(p.readAllStandardOutput()));
    }

    void runPreFlightCheckAsync(bool verboseLog) {
        auto &rm = LabRuntimeManager::instance();
        rm.ensurePythonSiteReady();

        QProcess *p = new QProcess(this);
        p->setProcessEnvironment(rm.buildEnhancedEnvironment());
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, p, verboseLog](int, QProcess::ExitStatus) {
            QString out = QString::fromUtf8(p->readAllStandardOutput());
            p->deleteLater();
            PreflightReport rep = parseDiagnosticOutput(out);
            applyReportToUi(rep);
            if (verboseLog) {
                logMsg(rep.summary, rep.ready ? "SUCCESS" : "WARN");
            }
        });
        p->start(rm.pythonExe(), {"-c", pythonDiagnosticScript()});
    }

    void applyReportToUi(const PreflightReport &rep) {
        m_lastReport = rep;
        if (rep.ready) {
            m_statusBanner->setText(rep.summary);
            m_statusBanner->setStyleSheet(
                "background-color: #0F5223; color: #6DD58C; border: 1px solid #1E7E34; "
                "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
            m_fixBtn->setText("✔ البيئة مكتملة");
        } else {
            m_statusBanner->setText("⚠ نواقص تمنع ثبات BROM:\n" + rep.summary);
            m_statusBanner->setStyleSheet(
                "background-color: #3C1F1F; color: #FCA5A5; border: 1px solid #7F1D1D; "
                "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
            m_fixBtn->setText("🔧 إصلاح النواقص تلقائياً");
        }
    }

    void autoFixMissingDependencies() {
        if (m_fixProc && m_fixProc->state() != QProcess::NotRunning) {
            logMsg("عملية الإصلاح جارية بالفعل، يرجى الانتظار...", "WARN");
            return;
        }
        auto &rm = LabRuntimeManager::instance();
        rm.ensurePythonSiteReady();

        if (m_lastReport.missingModules.isEmpty() && m_lastReport.libusbBackendOk &&
            !m_lastReport.usbdkServiceOk && !m_lastReport.libusbFilterOk) {
            launchUsbDkInstaller();
            return;
        }

        m_statusBanner->setText("⏳ جاري تثبيت المكتبات الناقصة ومزامنة libusb-1.0.dll تلقائياً...");
        logMsg("بدء الإصلاح التلقائي لمكتبات Python و libusb...", "INFO");

        m_fixProc = new QProcess(this);
        m_fixProc->setProcessEnvironment(rm.buildEnhancedEnvironment());
        connect(m_fixProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_fixProc) return;
            QString out = QString::fromUtf8(m_fixProc->readAllStandardOutput()).trimmed();
            if (!out.isEmpty()) logMsg(out.left(260), "OUTPUT");
        });
        connect(m_fixProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
            if (m_fixProc) { m_fixProc->deleteLater(); m_fixProc = nullptr; }

            auto &rm = LabRuntimeManager::instance();
            QString pyDir = QFileInfo(rm.pythonExe()).absolutePath();
            QDirIterator it(pyDir + "/Lib/site-packages", {"libusb-1.0.dll"}, QDir::Files, QDirIterator::Subdirectories);
            if (it.hasNext()) {
                QString foundDll = it.next();
                QString dstDll = pyDir + "/libusb-1.0.dll";
                QFile::remove(dstDll);
                if (QFile::copy(foundDll, dstDll)) {
                    logMsg("✔ تم نسخ libusb-1.0.dll تلقائياً بجانب python.exe.", "SUCCESS");
                }
            }

            logMsg(code == 0 ? "✔ اكتمل تثبيت المكتبات الأساسية." : "⚠ انتهى التثبيت برمز: " + QString::number(code),
                   code == 0 ? "SUCCESS" : "WARN");
            runPreFlightCheckAsync(true);
            if (m_onEnvFixed) m_onEnvFixed();

            if (!checkWindowsServiceRunningOrInstalled("UsbDk") &&
                !checkWindowsServiceRunningOrInstalled("libusb0")) {
                launchUsbDkInstaller();
            }
        });

        QStringList args = {
            "-m", "pip", "install", "--no-warn-script-location", "--prefer-binary", "--no-build-isolation",
            "setuptools", "wheel", "colorama", "pyusb", "libusb-package",
            "pycryptodome", "pycryptodomex", "pyserial", "lz4", "zstandard"
        };
        m_fixProc->start(rm.pythonExe(), args);
    }

    void launchUsbDkInstaller() {
        auto &rm = LabRuntimeManager::instance();
        QString msi = rm.usbdkMsiPath();
        if (!msi.isEmpty() && QFile::exists(msi)) {
            logMsg("تشغيل مثبّت تعريف UsbDk (أعد تشغيل الكمبيوتر بعد التثبيت لثبات BROM)...", "WARN");
            QProcess::startDetached("msiexec", {"/i", QDir::toNativeSeparators(msi)});
        } else {
            QDesktopServices::openUrl(QUrl::fromLocalFile(rm.envDir() + "/Runtime/drivers"));
            QMessageBox::information(this, "تعريف UsbDk مطلوب",
                "ضع ملف UsbDk_1.0.22_x64.msi داخل مجلد Runtime/drivers وثبّته لمنع فصل الهاتف بعد ثانيتين في وضع BROM.");
        }
    }

    void startBromHoldCapture() {
        if (!ensureEnvironmentReadySync()) return;

        stopHoldProcess();
        auto &rm = LabRuntimeManager::instance();
        m_bromHeld = false;

        m_statusBanner->setText("⏳ 1/2 جاري تسخين محرك Python و libusb... (لا توصّل الهاتف إلا عند ظهور الإشارة الخضراء)");
        m_statusBanner->setStyleSheet(
            "background-color: #3B2F0B; color: #FCD34D; border: 1px solid #854D0E; "
            "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");

        if (m_nativeCatchBtn) m_nativeCatchBtn->setEnabled(false);
        m_holdBtn->setEnabled(false);
        m_stopHoldBtn->setEnabled(true);

        m_holdProc = new QProcess(this);
        m_holdProc->setProcessEnvironment(rm.buildEnhancedEnvironment());
        m_holdProc->setWorkingDirectory(QFileInfo(rm.mtkScript()).absolutePath());
        m_holdProc->setProcessChannelMode(QProcess::MergedChannels);

        connect(m_holdProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_holdProc) return;
            QString chunk = QString::fromUtf8(m_holdProc->readAllStandardOutput());
            for (const QString &rawLine : chunk.split('\n', Qt::SkipEmptyParts)) {
                QString line = rawLine.trimmed();
                if (line.isEmpty()) continue;
                logMsg(line, "OUTPUT");

                if (line.contains("Waiting for device", Qt::CaseInsensitive) ||
                    line.contains("Port - Hint", Qt::CaseInsensitive) ||
                    line.contains("Preloader - Status: Waiting", Qt::CaseInsensitive)) {
                    m_statusBanner->setText(
                        "🟢 2/2 المحرك مستعد ويلتقط المنفذ الآن! أطفئ الهاتف تماماً ثم اضغط (رفع+خفض الصوت) ووصّل كابل USB.");
                    m_statusBanner->setStyleSheet(
                        "background-color: #0F5223; color: #6DD58C; border: 1px solid #22C55E; "
                        "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
                }

                if (line.contains("Successfully sent payload", Qt::CaseInsensitive) ||
                    line.contains("Protection disabled", Qt::CaseInsensitive) ||
                    line.contains("Device detected", Qt::CaseInsensitive) ||
                    line.contains("Handshake", Qt::CaseInsensitive)) {
                    m_bromHeld = true;
                    m_statusBanner->setText(
                        "🔒 تم التقاط الهاتف وتثبيت وضع BROM بنجاح (مؤقّت الفصل معطّل)! يمكنك الآن سحب boot أو التفليش بأمان دون فصل.");
                    m_statusBanner->setStyleSheet(
                        "background-color: #0C4A6E; color: #7DD3FC; border: 1px solid #38BDF8; "
                        "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
                }
            }
        });

        connect(m_holdProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
            if (m_holdProc) { m_holdProc->deleteLater(); m_holdProc = nullptr; }
            if (m_nativeCatchBtn) m_nativeCatchBtn->setEnabled(true);
            m_holdBtn->setEnabled(true);
            m_stopHoldBtn->setEnabled(false);

            if (code == 0 || m_bromHeld) {
                m_bromHeld = true;
                logMsg("✔ اكتمل تثبيت منفذ BROM وتعطيل الحماية — الهاتف الآن ثابت ولن يفصل حتى تنهي مهامك.", "SUCCESS");
            } else {
                logMsg("انتهى التقاط BROM برمز: " + QString::number(code) + " — تأكد من تثبيت UsbDk وإطفاء الهاتف قبل التوصيل.", "WARN");
            }
        });

        QStringList args = {"-u", rm.mtkScript()};
        if (m_extraArgsProvider) {
            args.append(m_extraArgsProvider());
        }
        args << "payload";

        logMsg("تشغيل محرك التقاط وتثبيت BROM: mtk.py " + args.mid(2).join(" "), "INFO");
        m_holdProc->start(rm.pythonExe(), args);
    }

    void startComRadar() {
        m_comTimer = new QTimer(this);
        connect(m_comTimer, &QTimer::timeout, this, [this]() {
            QSettings reg("HKEY_LOCAL_MACHINE\\HARDWARE\\DEVICEMAP\\SERIALCOMM", QSettings::NativeFormat);
            QStringList currentPorts;
            for (const QString &key : reg.childKeys()) {
                QString port = reg.value(key).toString();
                if (!port.isEmpty()) currentPorts << port;
            }
            currentPorts.sort();
            if (currentPorts != m_lastComPorts) {
                QStringList added;
                for (const QString &p : currentPorts) {
                    if (!m_lastComPorts.contains(p)) added << p;
                }
                m_lastComPorts = currentPorts;
                if (currentPorts.isEmpty()) {
                    m_radarLabel->setText("📡 رادار المنافذ: لا توجد منافذ COM نشطة");
                    m_radarLabel->setStyleSheet("color: #9BA3B0; font-size: 11px; font-weight: bold;");
                } else {
                    m_radarLabel->setText("📡 منافذ نشطة: " + currentPorts.join(" | "));
                    m_radarLabel->setStyleSheet("color: #6DD58C; font-size: 11px; font-weight: bold;");
                    if (!added.isEmpty()) {
                        logMsg("📡 رصد الرادار اتصال منفذ جديد: " + added.join(", "), "SUCCESS");
                    }
                }
            }
        });
        m_comTimer->start(800);
    }

    // =========================================================================
    // محرك المصافحة الأصلية بـ C++ عبر Win32 Serial (4 بايت + HW_CODE + WDT Off)
    // =========================================================================
    static QString chipNameFromHwCode(uint16_t code) {
        switch (code) {
            case 0x0321: return "MT6735";
            case 0x0335: return "MT6737M";
            case 0x0699: return "MT6739";
            case 0x0766: return "MT6765 (Helio P35/G35)";
            case 0x0707: return "MT6768 (Helio G80/G85)";
            case 0x0813: return "MT6761 (Helio A22)";
            case 0x0788: return "MT6771 (Helio P60/P70)";
            case 0x0725: return "MT6779 (Helio P90)";
            case 0x0950: return "MT6785 (Helio G90T/G95)";
            case 0x1208: return "MT6789 (Helio G99)";
            case 0x0816: return "MT6833 (Dimensity 700/810)";
            case 0x0989: return "MT6853 (Dimensity 720/800U)";
            case 0x0886: return "MT6873 (Dimensity 800/820)";
            case 0x0959: return "MT6885/89 (Dimensity 1000)";
            case 0x1129: return "MT6893 (Dimensity 1200)";
            case 0x6580: return "MT6580";
            default:
                return QString("MTK SoC (0x%1)").arg(code, 4, 16, QChar('0')).toUpper();
        }
    }

#ifdef Q_OS_WIN
    static QStringList enumerateSerialPortsWin32() {
        QStringList ports;
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            wchar_t valueName[256];
            wchar_t data[256];
            DWORD idx = 0;
            while (true) {
                DWORD nameLen = 256;
                DWORD dataBytes = sizeof(data) - sizeof(wchar_t);
                DWORD type = 0;
                LONG st = RegEnumValueW(hKey, idx++, valueName, &nameLen, nullptr, &type,
                                        reinterpret_cast<LPBYTE>(data), &dataBytes);
                if (st != ERROR_SUCCESS) break;
                if (type == REG_SZ) {
                    data[dataBytes / sizeof(wchar_t)] = L'\0';
                    QString p = QString::fromWCharArray(data).trimmed();
                    if (!p.isEmpty()) ports << p;
                }
            }
            RegCloseKey(hKey);
        }
        return ports;
    }

    static bool writeExact(HANDLE h, const uint8_t *buf, DWORD len) {
        DWORD total = 0;
        while (total < len) {
            DWORD written = 0;
            if (!WriteFile(h, buf + total, len - total, &written, nullptr) || written == 0) {
                return false;
            }
            total += written;
        }
        return true;
    }

    static bool readExact(HANDLE h, uint8_t *buf, DWORD len) {
        DWORD total = 0;
        while (total < len) {
            DWORD got = 0;
            if (!ReadFile(h, buf + total, len - total, &got, nullptr) || got == 0) {
                return false;
            }
            total += got;
        }
        return true;
    }

    static void putBe32(uint8_t *dst, uint32_t v) {
        dst[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
        dst[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
        dst[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
        dst[3] = static_cast<uint8_t>(v & 0xFF);
    }

    // المصافحة القياسية ذات الـ 4 بايتات (0xA0->0x5F, 0x0A->0xF5, 0x50->0xAF, 0x05->0xFA)
    static bool performBromHandshake4Bytes(HANDLE h, const std::atomic<bool> &cancelFlag) {
        const uint8_t txSeq[4] = {0xA0, 0x0A, 0x50, 0x05};
        const uint8_t rxSeq[4] = {0x5F, 0xF5, 0xAF, 0xFA};

        bool synced = false;
        for (int attempt = 0; attempt < 80 && !cancelFlag.load(); ++attempt) {
            uint8_t rx = 0;
            if (!writeExact(h, &txSeq[0], 1)) return false;
            if (readExact(h, &rx, 1) && rx == rxSeq[0]) {
                synced = true;
                break;
            }
            Sleep(6);
        }
        if (!synced) return false;

        for (int i = 1; i < 4; ++i) {
            uint8_t rx = 0;
            if (!writeExact(h, &txSeq[i], 1)) return false;
            if (!readExact(h, &rx, 1) || rx != rxSeq[i]) return false;
        }
        return true;
    }

    static bool bromGetHwCode(HANDLE h, uint16_t &hwCodeOut) {
        uint8_t cmd = 0xFD, echo = 0;
        if (!writeExact(h, &cmd, 1) || !readExact(h, &echo, 1) || echo != cmd) return false;
        uint8_t buf[4] = {0};
        if (!readExact(h, buf, 4)) return false;
        hwCodeOut = static_cast<uint16_t>((buf[0] << 8) | buf[1]);
        return true;
    }

    static bool bromGetTargetConfig(HANDLE h, uint32_t &cfgOut) {
        uint8_t cmd = 0xD8, echo = 0;
        if (!writeExact(h, &cmd, 1) || !readExact(h, &echo, 1) || echo != cmd) return false;
        uint8_t buf[6] = {0};
        if (!readExact(h, buf, 6)) return false;
        cfgOut = (static_cast<uint32_t>(buf[0]) << 24) |
                 (static_cast<uint32_t>(buf[1]) << 16) |
                 (static_cast<uint32_t>(buf[2]) << 8)  |
                  static_cast<uint32_t>(buf[3]);
        return true;
    }

    // تعطيل مؤقّت Watchdog Timer عبر CMD_WRITE32 (0xD4) لمنع فصل المنفذ بعد ثانيتين
    static bool bromDisableWatchdog(HANDLE h, uint16_t hwCode, uint16_t &statusOut) {
        uint32_t wdtAddr = (hwCode == 0x6572 || hwCode == 0x6582 || hwCode == 0x6592)
                               ? 0x10000000u : 0x10007000u;
        uint8_t cmd = 0xD4, echo = 0;
        if (!writeExact(h, &cmd, 1) || !readExact(h, &echo, 1) || echo != cmd) return false;

        uint8_t addrBe[4], cntBe[4], valBe[4], echo4[4], st[2];
        putBe32(addrBe, wdtAddr);
        putBe32(cntBe, 1u);
        putBe32(valBe, 0x22000000u); // مفتاح تعطيل WDT_MODE القياسي في معالجات MTK

        if (!writeExact(h, addrBe, 4) || !readExact(h, echo4, 4)) return false;
        if (!writeExact(h, cntBe, 4)  || !readExact(h, echo4, 4)) return false;
        if (!readExact(h, st, 2)) return false;
        statusOut = static_cast<uint16_t>((st[0] << 8) | st[1]);
        if (statusOut > 0x0001) return false;

        if (!writeExact(h, valBe, 4) || !readExact(h, echo4, 4)) return false;
        if (!readExact(h, st, 2)) return false;
        statusOut = static_cast<uint16_t>((st[0] << 8) | st[1]);
        return (statusOut <= 0x0001);
    }
#endif

    void startNativeCppBromCatcher() {
#ifndef Q_OS_WIN
        logMsg("محرك Win32 Serial متاح على نظام Windows فقط.", "WARN");
        return;
#else
        stopHoldProcess();
        m_bromHeld = false;
        m_cancelNativeCatch.store(false);
        const uint64_t sid = ++m_nativeSessionId;

        m_nativeCatchBtn->setEnabled(false);
        m_holdBtn->setEnabled(false);
        m_stopHoldBtn->setEnabled(true);

        m_statusBanner->setText(
            "🟢 رادار المصافحة الأصلية (C++ / 4-Byte) نشط الآن بزمن استجابة أقل من 20ms! "
            "أطفئ الهاتف واضغط زري الصوت ووصّل كابل USB فوراً.");
        m_statusBanner->setStyleSheet(
            "background-color: #0F5223; color: #6DD58C; border: 1px solid #22C55E; "
            "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
        logMsg("⚡ تشغيل رادار المصافحة الأصلية C++ (0xA0 0x0A 0x50 0x05) عبر Win32 Serial...", "INFO");

        // أخذ لقطة للمنافذ الحالية حتى نلتقط أي منفذ COM يظهر جديداً فور توصيل الهاتف
        QStringList baselineList = enumerateSerialPortsWin32();
        QSet<QString> baseline(baselineList.begin(), baselineList.end());

        m_nativeThread = std::thread([this, baseline, sid]() {
            QString caughtPort;
            HANDLE hPort = INVALID_HANDLE_VALUE;

            // 1. مراقبة فائقة السرعة (كل 15ms) لرصد منفذ COM جديد فور ظهوره
            while (!m_cancelNativeCatch.load()) {
                QStringList current = enumerateSerialPortsWin32();
                for (const QString &p : current) {
                    if (!baseline.contains(p)) {
                        std::wstring devPath = L"\\\\.\\" + p.toStdWString();
                        HANDLE h = CreateFileW(devPath.c_str(), GENERIC_READ | GENERIC_WRITE,
                                               0, nullptr, OPEN_EXISTING, 0, nullptr);
                        if (h != INVALID_HANDLE_VALUE) {
                            caughtPort = p;
                            hPort = h;
                            break;
                        }
                    }
                }
                if (hPort != INVALID_HANDLE_VALUE) break;
                Sleep(15);
            }

            if (hPort == INVALID_HANDLE_VALUE) {
                QMetaObject::invokeMethod(this, [this, sid]() {
                    if (sid != m_nativeSessionId.load()) return;
                    if (m_nativeThread.joinable()) m_nativeThread.join();
                    m_nativeCatchBtn->setEnabled(true);
                    m_holdBtn->setEnabled(true);
                    m_stopHoldBtn->setEnabled(false);
                    logMsg("⏹ تم إيقاف رادار المصافحة الأصلية.", "WARN");
                }, Qt::QueuedConnection);
                return;
            }

            // 2. ضبط إعدادات المنفذ التسلسلي ومهلة القراءة السريعة
            DCB dcb{};
            dcb.DCBlength = sizeof(dcb);
            if (GetCommState(hPort, &dcb)) {
                dcb.BaudRate = CBR_115200;
                dcb.ByteSize = 8;
                dcb.Parity   = NOPARITY;
                dcb.StopBits = ONESTOPBIT;
                dcb.fBinary  = TRUE;
                dcb.fDtrControl = DTR_CONTROL_ENABLE;
                dcb.fRtsControl = RTS_CONTROL_ENABLE;
                SetCommState(hPort, &dcb);
            }
            COMMTIMEOUTS to{};
            to.ReadIntervalTimeout         = 10;
            to.ReadTotalTimeoutConstant    = 60;
            to.ReadTotalTimeoutMultiplier  = 0;
            to.WriteTotalTimeoutConstant   = 60;
            SetCommTimeouts(hPort, &to);
            PurgeComm(hPort, PURGE_RXCLEAR | PURGE_TXCLEAR);

            // 3. تنفيذ مصافحة الـ 4 بايتات
            bool hsOk = performBromHandshake4Bytes(hPort, m_cancelNativeCatch);
            uint16_t hwCode = 0;
            uint32_t targetCfg = 0;
            uint16_t wdtStatus = 0xFFFF;
            bool hwOk = false, cfgOk = false, wdtOk = false;

            if (hsOk) {
                hwOk  = bromGetHwCode(hPort, hwCode);
                cfgOk = bromGetTargetConfig(hPort, targetCfg);
                wdtOk = bromDisableWatchdog(hPort, hwCode, wdtStatus);
            }

            CloseHandle(hPort);

            // 4. تحديث الواجهة والسجل بالنتائج التفصيلية
            QMetaObject::invokeMethod(this, [this, sid, caughtPort, hsOk, hwOk, hwCode, cfgOk, targetCfg, wdtOk, wdtStatus]() {
                if (sid != m_nativeSessionId.load()) return;
                if (m_nativeThread.joinable()) m_nativeThread.join();
                m_nativeCatchBtn->setEnabled(true);
                m_holdBtn->setEnabled(true);
                m_stopHoldBtn->setEnabled(false);

                if (!hsOk) {
                    m_statusBanner->setText(
                        QString("⚠ تم رصد %1 لكن فشلت مصافحة 4 بايت — قد يكون الهاتف دخل وضع Preloader مقفل أو أن تعريفاً آخر حجز المنفذ.")
                            .arg(caughtPort));
                    m_statusBanner->setStyleSheet(
                        "background-color: #3C1F1F; color: #FCA5A5; border: 1px solid #7F1D1D; "
                        "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
                    logMsg("✖ فشلت مصافحة 0xA0/0x0A/0x50/0x05 على " + caughtPort, "ERROR");
                    return;
                }

                m_bromHeld = wdtOk;
                QString chipStr = hwOk ? chipNameFromHwCode(hwCode) : "غير معروف";
                QString secStr;
                if (cfgOk) {
                    secStr = QString("SBC:%1 | SLA:%2 | DAA:%3")
                                 .arg((targetCfg & 0x01) ? "ON" : "OFF")
                                 .arg((targetCfg & 0x02) ? "ON" : "OFF")
                                 .arg((targetCfg & 0x04) ? "ON" : "OFF");
                }
                QString wdtStr = wdtOk
                    ? "تم تعطيل مؤقت الفصل (WDT Off) — المنفذ ثابت الآن"
                    : QString("لم يُعطَّل WDT مباشرة (رمز 0x%1 — يحتاج تجاوز Auth عبر mtk payload)")
                          .arg(wdtStatus, 4, 16, QChar('0')).toUpper();

                QString summary = QString("🔒 نجحت مصافحة 4 بايت على %1 | المعالج: %2 | %3 | %4")
                                      .arg(caughtPort, chipStr, secStr, wdtStr);
                m_statusBanner->setText(summary);
                m_statusBanner->setStyleSheet(
                    "background-color: #0C4A6E; color: #7DD3FC; border: 1px solid #38BDF8; "
                    "border-radius: 8px; padding: 8px 12px; font-size: 12px; font-weight: bold;");
                logMsg("✔ " + summary, "SUCCESS");
            }, Qt::QueuedConnection);
        });
#endif
    }
};

// ============================================================================
// مدير الخادم الخلفي الساخن لمحرك MTKClient (Zero-Latency Pre-Warmed Worker)
// ============================================================================
class MtkWarmWorker : public QObject {
public:
    using LineCallback   = std::function<void(const QString&, const QString&)>;
    using ReadyCallback  = std::function<void(bool)>;
    using FinishCallback = std::function<void(int)>;

    explicit MtkWarmWorker(LineCallback onLine, ReadyCallback onReady, QObject *parent = nullptr)
        : QObject(parent), m_onLine(std::move(onLine)), m_onReady(std::move(onReady)) {}

    ~MtkWarmWorker() override {
        shutdown();
    }

    bool isWarmReady() const {
        return m_proc && m_proc->state() == QProcess::Running && m_ready && !m_busy;
    }

    bool isBusy() const { return m_busy; }

    // بدء تسخين الخادم في الخلفية فور فتح تبويب MTK
    void startWarmup() {
        auto &rm = LabRuntimeManager::instance();
        QString mtkPy  = rm.mtkScript();
        if (mtkPy.isEmpty() || !QFile::exists(mtkPy)) {
            notifyReady(false);
            return;
        }
        QString daemon = resolveOrCreateDaemonScript();
        if (daemon.isEmpty()) {
            notifyReady(false);
            return;
        }
        if (m_proc && m_proc->state() == QProcess::Running) return;

        shutdown();
        rm.ensurePythonSiteReady();

        m_ready = false;
        m_busy  = false;
        m_lineBuf.clear();
        m_proc  = new QProcess(this);
        m_proc->setProcessEnvironment(rm.buildEnhancedEnvironment());
        m_proc->setWorkingDirectory(QFileInfo(mtkPy).absolutePath());
        m_proc->setProcessChannelMode(QProcess::MergedChannels);

        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_proc) return;
            m_lineBuf.append(m_proc->readAllStandardOutput());
            int idx = -1;
            while ((idx = m_lineBuf.indexOf('\n')) != -1) {
                QString line = QString::fromUtf8(m_lineBuf.left(idx)).trimmed();
                m_lineBuf.remove(0, idx + 1);
                if (line.isEmpty()) continue;

                if (line == "__MTK_DAEMON__:READY") {
                    m_ready = true;
                    notifyReady(true);
                    if (m_onLine) m_onLine("⚡ محرك MTK الخلفي ساخن وجاهز للالتقاط الفوري (0ms).", "SUCCESS");
                    continue;
                }
                if (line == "__MTK_DAEMON__:START") {
                    continue;
                }
                if (line.startsWith("__MTK_DAEMON__:DONE:")) {
                    int code = line.mid(QString("__MTK_DAEMON__:DONE:").size()).toInt();
                    m_busy = false;
                    auto cb = std::move(m_activeFinishCb);
                    m_activeFinishCb = nullptr;
                    if (cb) cb(code);
                    continue;
                }

                if (m_onLine) m_onLine(line, "OUTPUT");
            }
        });

        connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus) {
            bool wasBusy = m_busy;
            m_ready = false;
            m_busy  = false;
            if (m_proc) {
                m_proc->deleteLater();
                m_proc = nullptr;
            }
            notifyReady(false);

            if (wasBusy && m_activeFinishCb) {
                auto cb = std::move(m_activeFinishCb);
                m_activeFinishCb = nullptr;
                cb(code);
            }

            // إذا انتهت العملية بسبب os._exit() داخل mtkclient، نعيد تسخين نسخة نظيفة تلقائياً
            if (!m_shuttingDown) {
                QTimer::singleShot(500, this, [this]() { startWarmup(); });
            }
        });

        m_proc->start(rm.pythonExe(), {"-u", daemon, mtkPy});
    }

    // إرسال أمر mtk فوراً إلى الخادم الساخن بدون إقلاع Python من جديد
    bool dispatch(const QStringList &mtkArgs, FinishCallback onFinish) {
        if (!isWarmReady()) return false;

        auto &rm = LabRuntimeManager::instance();
        QJsonObject req;
        req["script"] = rm.mtkScript();
        QJsonArray arr;
        for (const QString &a : mtkArgs) arr.append(a);
        req["args"] = arr;

        m_busy = true;
        m_activeFinishCb = std::move(onFinish);

        QByteArray payload = QJsonDocument(req).toJson(QJsonDocument::Compact) + "\n";
        m_proc->write(payload);
        m_proc->waitForBytesWritten(1000);
        return true;
    }

    // عند ضغط إيقاف أو تحديث المكتبات: إنهاء العملية فوراً لتحرير UsbDk ثم إعادة التسخين في الخلفية
    void abortAndRespawn() {
        m_busy = false;
        m_ready = false;
        m_activeFinishCb = nullptr;
        m_lineBuf.clear();
        if (m_proc) {
            m_shuttingDown = true;
            if (m_proc->state() != QProcess::NotRunning) {
                m_proc->kill();
                m_proc->waitForFinished(1200);
            }
            m_proc->deleteLater();
            m_proc = nullptr;
            m_shuttingDown = false;
        }
        notifyReady(false);
        QTimer::singleShot(300, this, [this]() { startWarmup(); });
    }

    void shutdown() {
        m_shuttingDown = true;
        m_busy = false;
        m_ready = false;
        m_activeFinishCb = nullptr;
        m_lineBuf.clear();
        if (m_proc) {
            if (m_proc->state() == QProcess::Running) {
                m_proc->write("__QUIT__\n");
                m_proc->waitForFinished(500);
                if (m_proc->state() != QProcess::NotRunning) {
                    m_proc->kill();
                    m_proc->waitForFinished(1000);
                }
            }
            m_proc->deleteLater();
            m_proc = nullptr;
        }
        m_shuttingDown = false;
    }

private:
    LineCallback   m_onLine;
    ReadyCallback  m_onReady;
    FinishCallback m_activeFinishCb;
    QProcess      *m_proc = nullptr;
    QByteArray     m_lineBuf;
    bool           m_ready = false;
    bool           m_busy = false;
    bool           m_shuttingDown = false;

    void notifyReady(bool r) {
        if (m_onReady) m_onReady(r);
    }

    static QString daemonSourceCode() {
        return R"DAEMON(#!/usr/bin/env python3
# -*- coding: utf-8 -*-
import gc
import json
import os
import runpy
import sys
import traceback

READY_TAG = "__MTK_DAEMON__:READY"
START_TAG = "__MTK_DAEMON__:START"
DONE_TAG  = "__MTK_DAEMON__:DONE:"

def emit(line: str):
    sys.stdout.write(line + "\n")
    sys.stdout.flush()

def prewarm_mtk_modules(mtk_dir: str):
    if mtk_dir and os.path.isdir(mtk_dir) and mtk_dir not in sys.path:
        sys.path.insert(0, mtk_dir)

    py_dir = os.path.dirname(sys.executable)
    dll_path = os.path.join(py_dir, "libusb-1.0.dll")
    try:
        import usb.core
        import usb.backend.libusb1 as libusb1
        if os.path.exists(dll_path):
            libusb1.get_backend(find_library=lambda _: dll_path)
        else:
            libusb1.get_backend()
    except Exception:
        pass

    heavy_modules = [
        "colorama",
        "serial",
        "lz4",
        "Cryptodome.Cipher.AES",
        "Cryptodome.Hash.SHA256",
        "mtkclient.Library.mtk_class",
        "mtkclient.Library.mtk_main",
        "mtkclient.Library.Connection.usblib",
        "mtkclient.Library.DA.mtk_da_handler",
    ]
    for mod in heavy_modules:
        try:
            __import__(mod)
        except Exception:
            pass

def execute_mtk_command(mtk_script: str, args: list) -> int:
    old_argv = sys.argv[:]
    old_cwd = os.getcwd()
    mtk_dir = os.path.dirname(os.path.abspath(mtk_script))
    exit_code = 0

    try:
        os.chdir(mtk_dir)
        sys.argv = [mtk_script] + [str(a) for a in args]
        runpy.run_path(mtk_script, run_name="__main__")
    except SystemExit as se:
        if isinstance(se.code, int):
            exit_code = se.code
        elif se.code is None:
            exit_code = 0
        else:
            emit(str(se.code))
            exit_code = 1
    except Exception:
        traceback.print_exc()
        exit_code = 1
    finally:
        sys.argv = old_argv
        try:
            os.chdir(old_cwd)
        except Exception:
            pass
        gc.collect()
        sys.stdout.flush()
        sys.stderr.flush()

    return exit_code

def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

    mtk_script = sys.argv[1] if len(sys.argv) > 1 else ""
    mtk_dir = os.path.dirname(os.path.abspath(mtk_script)) if mtk_script else ""

    prewarm_mtk_modules(mtk_dir)
    emit(READY_TAG)

    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        if line == "__QUIT__":
            break

        try:
            req = json.loads(line)
            script = req.get("script") or mtk_script
            args = req.get("args") or []
        except Exception as e:
            emit(f"ERROR: Invalid daemon JSON request: {e}")
            emit(f"{DONE_TAG}1")
            continue

        emit(START_TAG)
        code = execute_mtk_command(script, args)
        emit(f"{DONE_TAG}{code}")

if __name__ == "__main__":
    main()
)DAEMON";
    }

    static QString resolveOrCreateDaemonScript() {
        auto &rm = LabRuntimeManager::instance();
        QStringList existingCands = {
            rm.envDir() + "/scripts/mtk_daemon.py",
            rm.appDir() + "/scripts/mtk_daemon.py",
            rm.envDir() + "/Engines/mtkclient/mtk_daemon.py"
        };
        for (const QString &p : existingCands) {
            if (QFile::exists(p)) return p;
        }

        // إنشاء mtk_daemon.py تلقائياً داخل مجلد البيئات (أو المجلد المؤقت كخيار احتياطي)
        QString target = rm.envDir() + "/scripts/mtk_daemon.py";
        QDir().mkpath(rm.envDir() + "/scripts");
        QFile f(target);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            target = QDir::tempPath() + "/abdullah_mtk_daemon.py";
            f.setFileName(target);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
                return QString();
            }
        }
        f.write(daemonSourceCode().toUtf8());
        f.close();
        return target;
    }
};

// ============================================================================
// صفحة مختبر المعالجات والسوفتوير المتقدم (MediaTek + Qualcomm EDL + ROMs)
// ============================================================================
class MtkEdlLabPage : public QWidget {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    explicit MtkEdlLabPage(LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)) {
        LabRuntimeManager::instance().ensurePythonSiteReady();
        buildUi();

        // تشغيل الخادم الخلفي الساخن لمحرك mtkclient فور فتح الصفحة
        m_warmWorker = new MtkWarmWorker(
            [this](const QString &line, const QString &lvl) {
                logMsg(line, lvl);
                if (line.contains("Waiting for device", Qt::CaseInsensitive) ||
                    line.contains("Port - Hint", Qt::CaseInsensitive) ||
                    line.contains("Preloader - Status: Waiting", Qt::CaseInsensitive)) {
                    setStatus("🟢 المحرك الساخن يلتقط منفذ BROM الآن — وصّل الهاتف وهو مطفأ مع الضغط على زري الصوت!",
                              true, false, true);
                }
            },
            [this](bool ready) {
                if (ready && (!m_activeProc || m_activeProc->state() == QProcess::NotRunning) &&
                    (!m_warmWorker || !m_warmWorker->isBusy())) {
                    setStatus("⚡ محرك MTK الساخن جاهز (0ms) — اضغط سحب boot أو أي عملية ووصّل الهاتف فوراً.", false, false);
                }
            },
            this
        );

        if (m_bromGuard) {
            m_bromGuard->setOnEnvFixedCallback([this]() {
                if (m_warmWorker) m_warmWorker->abortAndRespawn();
            });
        }
        QTimer::singleShot(700, this, [this]() {
            if (m_warmWorker) m_warmWorker->startWarmup();
        });
    }

    ~MtkEdlLabPage() override {
        if (m_warmWorker) m_warmWorker->shutdown();
        stopActiveEngine(false);
    }

private:
    LogCallback m_logger;
    QProcess *m_activeProc = nullptr;
    QLabel *m_statusBanner = nullptr;
    QPushButton *m_stopBtn = nullptr;
    MtkBromGuardPanel *m_bromGuard = nullptr;
    MtkWarmWorker *m_warmWorker = nullptr;

    // عناصر MediaTek + ثبات وضع البروم
    QLineEdit *mtkCustomCmdInput = nullptr;
    QLineEdit *mtkPreloaderInput = nullptr;
    QLineEdit *mtkDaInput = nullptr;
    QCheckBox *chkMtkCrashPl = nullptr;

    // عناصر Qualcomm EDL
    QLineEdit *edlHwidInput = nullptr;
    QLineEdit *edlPkHashInput = nullptr;
    QLineEdit *edlModelInput = nullptr;
    QLineEdit *edlLoaderPathInput = nullptr;
    QLabel *edlMatchInfoLbl = nullptr;
    QLineEdit *edlCustomCmdInput = nullptr;

    // عناصر Payload Dumper & ABE
    QLineEdit *payloadFileInput = nullptr;
    QLineEdit *payloadOutDirInput = nullptr;
    QLineEdit *payloadOldDirInput = nullptr;
    QLineEdit *payloadPartsInput = nullptr;
    QLineEdit *abeInputFile = nullptr;
    QLineEdit *abeOutputFile = nullptr;
    QLineEdit *abePasswordInput = nullptr;

    void logMsg(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[Chipset-Lab] " + msg, level);
    }

    bool isAnyEngineBusy() const {
        return (m_activeProc && m_activeProc->state() != QProcess::NotRunning) ||
               (m_warmWorker && m_warmWorker->isBusy());
    }

    void setStatus(const QString &text, bool busy = false, bool isError = false, bool isReadySignal = false) {
        m_statusBanner->setText(text);
        m_stopBtn->setEnabled(busy);
        if (isError) {
            m_statusBanner->setStyleSheet("background-color: #3C1919; color: #F2B8B5; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else if (isReadySignal) {
            m_statusBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border: 1px solid #22C55E; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else if (busy) {
            m_statusBanner->setStyleSheet("background-color: #3C2F19; color: #FCD34D; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else {
            m_statusBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        }
    }

    void stopActiveEngine(bool allowWarmRespawn = true) {
        if (m_bromGuard) m_bromGuard->stopHoldProcess();

        if (m_warmWorker && m_warmWorker->isBusy()) {
            if (allowWarmRespawn) {
                m_warmWorker->abortAndRespawn();
                setStatus("⏹ تم إيقاف المحرك الساخن وجاري إعادة تسخينه...", false, false);
            } else {
                m_warmWorker->shutdown();
            }
            logMsg("⏹ تم إيقاف عملية المحرك الساخن يدوياً.", "WARN");
        }

        if (m_activeProc && m_activeProc->state() != QProcess::NotRunning) {
            m_activeProc->kill();
            m_activeProc->waitForFinished(1500);
            logMsg("⏹ تم إيقاف العملية الجارية يدوياً.", "WARN");
        }
    }

    void launchAsyncProcess(const QString &program, const QStringList &args,
                            const QString &workDir, const QString &taskTitle,
                            const QString &waitingHint = QString(),
                            bool recheckBromGuardOnFinish = false) {
        if (isAnyEngineBusy()) {
            QMessageBox::information(this, "عملية قيد التنفيذ", "يوجد محرك يعمل حالياً في مختبر المعالجات. أوقفه أولاً أو انتظر انتهاءه.");
            return;
        }

        LabRuntimeManager::instance().ensurePythonSiteReady();
        m_activeProc = new QProcess(this);
        m_activeProc->setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
        if (!workDir.isEmpty() && QDir(workDir).exists()) {
            m_activeProc->setWorkingDirectory(workDir);
        }

        setStatus(waitingHint.isEmpty() ? ("⏳ جاري التنفيذ: " + taskTitle) : waitingHint, true, false);
        logMsg("تشغيل: " + program + " " + args.join(" "), "INFO");

        auto handleLiveLine = [this, taskTitle](const QString &cleanLine, const QString &lvl) {
            logMsg(cleanLine, lvl);
            if (cleanLine.contains("Waiting for device", Qt::CaseInsensitive) ||
                cleanLine.contains("Port - Hint", Qt::CaseInsensitive) ||
                cleanLine.contains("Preloader - Status: Waiting", Qt::CaseInsensitive)) {
                setStatus("🟢 المحرك جاهز ويلتقط المنفذ الآن (" + taskTitle + ") — أطفئ الهاتف واضغط زري الصوت ووصّل USB فوراً!",
                          true, false, true);
            }
        };

        connect(m_activeProc, &QProcess::readyReadStandardOutput, this, [this, handleLiveLine]() {
            if (!m_activeProc) return;
            QString out = QString::fromUtf8(m_activeProc->readAllStandardOutput()).trimmed();
            for (const QString &l : out.split('\n', Qt::SkipEmptyParts)) {
                handleLiveLine(l.trimmed(), "OUTPUT");
            }
        });

        connect(m_activeProc, &QProcess::readyReadStandardError, this, [this, handleLiveLine]() {
            if (!m_activeProc) return;
            QString err = QString::fromUtf8(m_activeProc->readAllStandardError()).trimmed();
            for (const QString &l : err.split('\n', Qt::SkipEmptyParts)) {
                handleLiveLine(l.trimmed(), "WARN");
            }
        });

        connect(m_activeProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, taskTitle, recheckBromGuardOnFinish](int code, QProcess::ExitStatus) {
            if (code == 0) {
                setStatus("✔ اكتملت العملية بنجاح: " + taskTitle, false, false);
                logMsg("✔ اكتمل: " + taskTitle, "SUCCESS");
            } else {
                setStatus("⚠ انتهت العملية برمز (" + QString::number(code) + "): " + taskTitle, false, true);
                logMsg("انتهت العملية برمز خروج: " + QString::number(code), "ERROR");
            }
            if (m_activeProc) {
                m_activeProc->deleteLater();
                m_activeProc = nullptr;
            }
            if (recheckBromGuardOnFinish) {
                if (m_bromGuard) m_bromGuard->triggerRecheck(true);
                if (m_warmWorker) m_warmWorker->abortAndRespawn();
            }
        });

        m_activeProc->start(program, args);
    }

    void buildUi() {
        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);

        QFrame *card = new QFrame(this);
        card->setObjectName("Card");
        QVBoxLayout *layout = new QVBoxLayout(card);
        layout->setContentsMargins(18, 14, 18, 14);
        layout->setSpacing(10);

        QHBoxLayout *hdr = new QHBoxLayout();
        QLabel *title = new QLabel("🔬 مختبر المعالجات والسوفتوير المتقدم (MediaTek BROM + Qualcomm EDL + Payload + ABE)", card);
        title->setStyleSheet("font-size: 15px; font-weight: bold; color: #E3E3E3;");

        m_stopBtn = new QPushButton("⏹ إيقاف المحرك الحالي", card);
        m_stopBtn->setProperty("class", "DangerBtn");
        m_stopBtn->setEnabled(false);
        connect(m_stopBtn, &QPushButton::clicked, this, [this]() { stopActiveEngine(); });

        hdr->addWidget(title);
        hdr->addStretch();
        hdr->addWidget(m_stopBtn);
        layout->addLayout(hdr);

        m_statusBanner = new QLabel("● جاري تسخين محرك MTK الخلفي... اضغط على العملية المطلوبة ثم وصّل الهاتف وهو مطفأ مع الضغط على زري الصوت.", card);
        m_statusBanner->setStyleSheet("background-color: #131314; color: #6DD58C; border: 1px solid #282A2C; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        layout->addWidget(m_statusBanner);

        QTabWidget *tabs = new QTabWidget(card);
        tabs->setStyleSheet(R"CSS(
            QTabWidget::pane {
                border: 1px solid #282A2C;
                border-radius: 10px;
                background-color: #131314;
                padding: 8px;
            }
            QTabBar::tab {
                background-color: #1E1F20;
                color: #C4C7C5;
                padding: 9px 18px;
                margin-left: 4px;
                border-top-left-radius: 8px;
                border-top-right-radius: 8px;
                font-weight: bold;
            }
            QTabBar::tab:selected {
                background-color: #004A77;
                color: #C2E7FF;
            }
        )CSS");

        tabs->addTab(createMtkTab(), "⚡ MediaTek (BROM / Preloader)");
        tabs->addTab(createQualcommEdlTab(), "🔥 Qualcomm EDL 9008 (Auto-Loader)");
        tabs->addTab(createRomAndAbeTab(), "📦 استوديو الرومات (Payload + ABE)");
        layout->addWidget(tabs, 1);

        outer->addWidget(card);
    }

    // =========================================================================
    // 1. تبويب MediaTek (حارس BROM الذكي + الخادم الخلفي الساخن + mtkclient)
    // =========================================================================
    QStringList buildMtkExtraFlags() const {
        QStringList flags;
        if (mtkPreloaderInput) {
            QString pl = mtkPreloaderInput->text().trimmed();
            if (!pl.isEmpty() && QFile::exists(pl)) flags << "--preloader" << pl;
        }
        if (mtkDaInput) {
            QString da = mtkDaInput->text().trimmed();
            if (!da.isEmpty() && QFile::exists(da)) flags << "--loader" << da;
        }
        if (chkMtkCrashPl && chkMtkCrashPl->isChecked()) flags << "--crash";
        return flags;
    }

    QStringList buildMtkBaseArgs(const QStringList &opArgs) const {
        auto &rm = LabRuntimeManager::instance();
        QStringList args;
        args << "-u" << rm.mtkScript(); // -u يمنع تأخير المخرجات الحية في السجل
        args.append(buildMtkExtraFlags());
        args.append(opArgs);
        return args;
    }

    void runMtkOp(const QStringList &opArgs, const QString &title, bool askConfirm = false) {
        if (isAnyEngineBusy()) {
            QMessageBox::information(this, "عملية قيد التنفيذ", "يوجد محرك يعمل حالياً في مختبر المعالجات. أوقفه أولاً أو انتظر انتهاءه.");
            return;
        }

        if (m_bromGuard) {
            m_bromGuard->stopHoldProcess();
            if (!m_bromGuard->ensureEnvironmentReadySync()) return;
        }

        auto &rm = LabRuntimeManager::instance();
        if (rm.mtkScript().isEmpty()) {
            QMessageBox::warning(this, "محرك مفقود", "لم يتم العثور على Engines/mtkclient/mtk.py!");
            return;
        }
        if (askConfirm) {
            auto ans = QMessageBox::warning(this, "تأكيد عملية حساسة",
                "هل أنت متأكد من تنفيذ عملية MediaTek التالية؟\n\n" + title + "\nالأمر: mtk " + opArgs.join(" "),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }

        // المسار السريع: إرسال مباشر للخادم الخلفي الساخن (0ms بدون إعادة إقلاع Python)
        QStringList fullArgs = buildMtkExtraFlags();
        fullArgs.append(opArgs);

        if (m_warmWorker && m_warmWorker->isWarmReady()) {
            setStatus("🟢 المحرك الساخن يعمل الآن (" + title + ") — أطفئ الهاتف واضغط زري الصوت ووصّل USB فوراً!",
                      true, false, true);
            logMsg("⚡ إرسال فوري للخادم الساخن: mtk " + fullArgs.join(" "), "INFO");
            m_warmWorker->dispatch(fullArgs, [this, title](int code) {
                if (code == 0) {
                    setStatus("✔ اكتملت العملية بنجاح: " + title, false, false);
                    logMsg("✔ اكتمل: " + title, "SUCCESS");
                } else {
                    setStatus("⚠ انتهت العملية برمز (" + QString::number(code) + "): " + title, false, true);
                    logMsg("انتهت العملية برمز خروج: " + QString::number(code), "ERROR");
                }
            });
            return;
        }

        // مسار احتياطي تلقائي إذا لم يكتمل تسخين الخادم بعد
        if (m_warmWorker) m_warmWorker->startWarmup();
        QString waitMsg = "⏳ جاري تسخين محرك Python (" + title + ") — لا توصّل الهاتف إلا عند تحول الشريط للأخضر (أو وصّله إذا كان مثبتاً مسبقاً في BROM)...";
        launchAsyncProcess(rm.pythonExe(), buildMtkBaseArgs(opArgs),
                           QFileInfo(rm.mtkScript()).absolutePath(), title, waitMsg);
    }

    // مزامنة جميع مكتبات Python و libusb-1.0.dll مباشرة من داخل التبويب
    void syncAllMtkLibrariesNow() {
        auto &rm = LabRuntimeManager::instance();
        rm.ensurePythonSiteReady();
        QString pyExe = rm.pythonExe();
        QString pyDir = QFileInfo(pyExe).absolutePath();
        QString reqFile = QFileInfo(rm.mtkScript()).absolutePath() + "/requirements.txt";

        QString psScript = QString(R"PS(
$py = '%1'
$pyDir = '%2'
$req = '%3'
& $py -m pip install --no-warn-script-location --prefer-binary --no-build-isolation --upgrade setuptools wheel colorama pyusb libusb-package pycryptodome pycryptodomex pyserial protobuf lz4 zstandard mock requests
& $py -m pip install --no-warn-script-location --no-build-isolation fusepy 2>$null
if (Test-Path $req) {
    & $py -m pip install --no-warn-script-location --prefer-binary --no-build-isolation -r $req 2>$null
}
$dll = Get-ChildItem -Path (Join-Path $pyDir 'Lib\site-packages') -Recurse -Filter 'libusb-1.0.dll' -ErrorAction SilentlyContinue | Select-Object -First 1
if ($dll) {
    Copy-Item $dll.FullName -Destination (Join-Path $pyDir 'libusb-1.0.dll') -Force
    Write-Output 'OK: libusb-1.0.dll synced into Runtime/python'
}
)PS").arg(QDir::toNativeSeparators(pyExe).replace("'", "''"),
          QDir::toNativeSeparators(pyDir).replace("'", "''"),
          QDir::toNativeSeparators(reqFile).replace("'", "''"));

        launchAsyncProcess("powershell", {"-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", psScript},
                           pyDir, "مزامنة جميع مكتبات Python و libusb لـ MTKClient", QString(), true);
    }

    // إصلاح فصل الهاتف في وضع البروم على ويندوز (طاقة USB + سجل VID_0E8D + فحص/تثبيت UsbDk)
    void fixBromDisconnectOnWindows() {
        auto &rm = LabRuntimeManager::instance();
        QString usbdkMsi = rm.usbdkMsiPath();

        QString psFix = QString(R"PS(
# 1. تعطيل USB Selective Suspend على البطارية والكهرباء لمنع فصل منافذ البروم
powercfg /SETACVALUEINDEX SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
powercfg /SETDCVALUEINDEX SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
powercfg /SETACTIVE SCHEME_CURRENT

# 2. تعطيل خفض الطاقة التلقائي عن جميع أجهزة MediaTek (VID_0E8D) في سجل ويندوز
$mtkKeys = Get-ChildItem -Path 'HKLM:\SYSTEM\CurrentControlSet\Enum\USB' -ErrorAction SilentlyContinue | Where-Object { $_.PSChildName -like 'VID_0E8D*' }
foreach ($k in $mtkKeys) {
    Get-ChildItem -Path $k.PSPath -ErrorAction SilentlyContinue | ForEach-Object {
        $dp = Join-Path $_.PSPath 'Device Parameters'
        if (Test-Path $dp) {
            Set-ItemProperty -Path $dp -Name 'EnhancedPowerManagementEnabled' -Value 0 -Type DWord -ErrorAction SilentlyContinue
            Set-ItemProperty -Path $dp -Name 'AllowIdleIrpInD3' -Value 0 -Type DWord -ErrorAction SilentlyContinue
            Set-ItemProperty -Path $dp -Name 'DeviceSelectiveSuspended' -Value 0 -Type DWord -ErrorAction SilentlyContinue
        }
    }
}

# 3. التحقق من وجود خدمة UsbDk وتشغيل المثبت إذا لم تكن موجودة
$svc = Get-Service -Name 'UsbDk' -ErrorAction SilentlyContinue
if (-not $svc) {
    $msi = '%1'
    if ($msi -and (Test-Path $msi)) {
        Start-Process msiexec.exe -ArgumentList "/i `"$msi`" /passive" -Wait
    }
}
)PS").arg(QDir::toNativeSeparators(usbdkMsi).replace("'", "''"));

        QString scriptFile = QDir::tempPath() + "/abdullah_fix_brom.ps1";
        QFile f(scriptFile);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            f.write(psFix.toUtf8());
            f.close();
        }

        logMsg("جاري تشغيل أداة إصلاح فصل البروم بصلاحية المسؤول (تعطيل USB Selective Suspend + إصلاح VID_0E8D + UsbDk)...", "WARN");
        QString elevateCmd = QString("Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File \"%1\"' -Wait")
                                 .arg(QDir::toNativeSeparators(scriptFile));

        launchAsyncProcess("powershell", {"-NoProfile", "-Command", elevateCmd},
                           QDir::tempPath(),
                           "تطبيق إصلاح فصل البروم (USB Power + UsbDk)", QString(), true);
    }

    QWidget* createMtkTab() {
        QWidget *w = new QWidget(this);
        QVBoxLayout *lay = new QVBoxLayout(w);
        lay->setSpacing(9);

        // لوحة الفحص المسبق ومثبّت منفذ BROM الذكي + رادار المنافذ
        m_bromGuard = new MtkBromGuardPanel(m_logger, w);
        m_bromGuard->setExtraArgsProvider([this]() { return buildMtkExtraFlags(); });
        lay->addWidget(m_bromGuard);

        // ملفات Preloader و DA اختيارية
        QHBoxLayout *optRow = new QHBoxLayout();
        mtkPreloaderInput = new QLineEdit(w);
        mtkPreloaderInput->setPlaceholderText("ملف Preloader مخصص (اختياري)...");
        QPushButton *browsePl = new QPushButton("📂 Preloader", w);
        browsePl->setProperty("class", "SecondaryBtn");
        connect(browsePl, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف Preloader", LabRuntimeManager::instance().envDir() + "/Engines/mtkclient/mtkclient/Loader/Preloader");
            if (!f.isEmpty()) mtkPreloaderInput->setText(f);
        });

        mtkDaInput = new QLineEdit(w);
        mtkDaInput->setPlaceholderText("ملف DA مخصص (اختياري)...");
        QPushButton *browseDa = new QPushButton("📂 DA", w);
        browseDa->setProperty("class", "SecondaryBtn");
        connect(browseDa, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف Download Agent (DA)", LabRuntimeManager::instance().envDir() + "/Engines/mtkclient/mtkclient/Loader");
            if (!f.isEmpty()) mtkDaInput->setText(f);
        });

        optRow->addWidget(mtkPreloaderInput, 1);
        optRow->addWidget(browsePl);
        optRow->addWidget(mtkDaInput, 1);
        optRow->addWidget(browseDa);
        lay->addLayout(optRow);

        // صف أدوات منع فصل البروم على ويندوز ومزامنة المكتبات
        QHBoxLayout *bromFixRow = new QHBoxLayout();
        chkMtkCrashPl = new QCheckBox("⚡ إجبار التحويل من Preloader إلى BROM (--crash)", w);
        chkMtkCrashPl->setStyleSheet("color: #FCD34D; font-weight: bold; font-size: 12px;");

        QPushButton *btnFixBromWin = new QPushButton("🛠️ إصلاح فصل البروم (USB Power + UsbDk)", w);
        btnFixBromWin->setProperty("class", "SecondaryBtn");
        connect(btnFixBromWin, &QPushButton::clicked, this, [this]() { fixBromDisconnectOnWindows(); });

        QPushButton *btnSyncPy = new QPushButton("🐍 مزامنة مكتبات MTK", w);
        btnSyncPy->setProperty("class", "SecondaryBtn");
        connect(btnSyncPy, &QPushButton::clicked, this, [this]() { syncAllMtkLibrariesNow(); });

        bromFixRow->addWidget(chkMtkCrashPl);
        bromFixRow->addStretch();
        bromFixRow->addWidget(btnFixBromWin);
        bromFixRow->addWidget(btnSyncPy);
        lay->addLayout(bromFixRow);

        // الصف الأول: القراءة وسحب boot.img و init_boot.img والأقسام الحساسة
        QHBoxLayout *r1 = new QHBoxLayout();
        QPushButton *btnGpt = new QPushButton("📋 قراءة الأقسام (printgpt)", w);
        btnGpt->setProperty("class", "ActionBtn");
        connect(btnGpt, &QPushButton::clicked, this, [this]() {
            runMtkOp({"printgpt"}, "قراءة جدول أقسام MediaTek (GPT)");
        });

        QPushButton *btnDumpBootOnly = new QPushButton("🥾 سحب boot.img فقط", w);
        btnDumpBootOnly->setProperty("class", "ActionBtn");
        connect(btnDumpBootOnly, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString dumpDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/MTK_Boot_" + ts;
            QDir().mkpath(dumpDir);
            runMtkOp({"r", "boot", dumpDir + "/boot.img"}, "سحب boot.img إلى " + dumpDir);
        });

        QPushButton *btnDumpBootVb = new QPushButton("🥾 سحب boot + vbmeta", w);
        btnDumpBootVb->setProperty("class", "SecondaryBtn");
        connect(btnDumpBootVb, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString dumpDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/MTK_Boot_" + ts;
            QDir().mkpath(dumpDir);
            runMtkOp({"r", "boot,vbmeta", dumpDir + "/boot.img," + dumpDir + "/vbmeta.img"},
                     "سحب boot و vbmeta إلى " + dumpDir);
        });

        QPushButton *btnDumpInitBoot = new QPushButton("🥾 سحب init_boot (A13+)", w);
        btnDumpInitBoot->setProperty("class", "SecondaryBtn");
        connect(btnDumpInitBoot, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString dumpDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/MTK_InitBoot_" + ts;
            QDir().mkpath(dumpDir);
            runMtkOp({"r", "init_boot", dumpDir + "/init_boot.img"}, "سحب init_boot.img إلى " + dumpDir);
        });

        QPushButton *btnBackupSec = new QPushButton("💾 سحب nvram/nvdata/seccfg", w);
        btnBackupSec->setProperty("class", "SecondaryBtn");
        connect(btnBackupSec, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString dumpDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/MTK_Sec_" + ts;
            QDir().mkpath(dumpDir);
            runMtkOp({"r", "nvram,nvdata,seccfg,proinfo",
                      dumpDir + "/nvram.bin," + dumpDir + "/nvdata.bin," + dumpDir + "/seccfg.bin," + dumpDir + "/proinfo.bin"},
                     "سحب احتياطي للأقسام الحساسة إلى " + dumpDir);
        });

        r1->addWidget(btnGpt);
        r1->addWidget(btnDumpBootOnly);
        r1->addWidget(btnDumpBootVb);
        r1->addWidget(btnDumpInitBoot);
        r1->addWidget(btnBackupSec);
        r1->addStretch();
        lay->addLayout(r1);

        // الصف الثاني: عمليات الصيانة والفك والواجهة الرسومية
        QHBoxLayout *r2 = new QHBoxLayout();
        QPushButton *btnFrp = new QPushButton("🔓 تخطي FRP", w);
        btnFrp->setProperty("class", "DangerBtn");
        connect(btnFrp, &QPushButton::clicked, this, [this]() {
            runMtkOp({"e", "frp"}, "مسح قسم الحماية FRP", true);
        });

        QPushButton *btnUnlockBl = new QPushButton("🗝️ فتح البوتلودر (seccfg)", w);
        btnUnlockBl->setProperty("class", "DangerBtn");
        connect(btnUnlockBl, &QPushButton::clicked, this, [this]() {
            runMtkOp({"da", "seccfg", "unlock"}, "فتح البوتلودر عبر seccfg unlock", true);
        });

        QPushButton *btnFormat = new QPushButton("🧹 ضبط مصنع (userdata)", w);
        btnFormat->setProperty("class", "DangerBtn");
        connect(btnFormat, &QPushButton::clicked, this, [this]() {
            runMtkOp({"e", "metadata,userdata,md_udc"}, "مسح بيانات المستخدم وضبط المصنع", true);
        });

        QPushButton *btnGui = new QPushButton("🖥️ واجهة mtk_gui الكاملة", w);
        btnGui->setProperty("class", "SecondaryBtn");
        connect(btnGui, &QPushButton::clicked, this, [this]() {
            if (m_bromGuard && !m_bromGuard->ensureEnvironmentReadySync()) return;
            auto &rm = LabRuntimeManager::instance();
            rm.ensurePythonSiteReady();
            if (rm.mtkGuiScript().isEmpty()) {
                QMessageBox::warning(this, "ملف مفقود", "لم يتم العثور على mtk_gui.py");
                return;
            }
            QProcess *guiProc = new QProcess(this);
            guiProc->setProcessEnvironment(rm.buildEnhancedEnvironment());
            guiProc->setWorkingDirectory(QFileInfo(rm.mtkGuiScript()).absolutePath());
            guiProc->start(rm.pythonExe(), {"-u", rm.mtkGuiScript()});
            logMsg("تم تشغيل واجهة mtk_gui.py المستقلة.", "SUCCESS");
        });

        QPushButton *btnMount = new QPushButton("💽 تركيب الأقسام (WinFsp)", w);
        btnMount->setProperty("class", "SecondaryBtn");
        connect(btnMount, &QPushButton::clicked, this, [this]() {
            QString mountPt = LabRuntimeManager::instance().workspacesDir() + "/MTK_Mount";
            QDir().mkpath(mountPt);
            runMtkOp({"fs", mountPt}, "تركيب أقسام الهاتف كنظام ملفات في " + mountPt);
        });

        r2->addWidget(btnFrp);
        r2->addWidget(btnUnlockBl);
        r2->addWidget(btnFormat);
        r2->addWidget(btnGui);
        r2->addWidget(btnMount);
        r2->addStretch();
        lay->addLayout(r2);

        // سطر أوامر mtk.py حر
        QHBoxLayout *cmdRow = new QHBoxLayout();
        mtkCustomCmdInput = new QLineEdit(w);
        mtkCustomCmdInput->setPlaceholderText("أمر mtk حر (مثال: r boot boot.img أو payload أو reset)...");
        QPushButton *runCustomBtn = new QPushButton("▶️ تنفيذ mtk", w);
        runCustomBtn->setProperty("class", "ActionBtn");
        auto doCustom = [this]() {
            QString txt = mtkCustomCmdInput->text().trimmed();
            if (txt.isEmpty()) return;
            runMtkOp(QProcess::splitCommand(txt), "أمر MTK مخصص: " + txt);
        };
        connect(runCustomBtn, &QPushButton::clicked, this, doCustom);
        connect(mtkCustomCmdInput, &QLineEdit::returnPressed, this, doCustom);

        cmdRow->addWidget(mtkCustomCmdInput, 1);
        cmdRow->addWidget(runCustomBtn);
        lay->addLayout(cmdRow);

        lay->addStretch();
        return w;
    }

    // =========================================================================
    // 2. تبويب Qualcomm EDL 9008 (المطابقة التلقائية للودر + Firehose)
    // =========================================================================
    void runEdlOp(const QStringList &opArgs, const QString &title, bool askConfirm = false) {
        auto &rm = LabRuntimeManager::instance();
        if (rm.edlScript().isEmpty()) {
            QMessageBox::warning(this, "محرك EDL غير مضاف",
                "لم يتم العثور على محرك bkerler/edl داخل Engines/edl/edl.py.");
            return;
        }
        if (askConfirm) {
            auto ans = QMessageBox::warning(this, "تأكيد عملية EDL حساسة",
                "هل أنت متأكد من تنفيذ عملية Qualcomm EDL التالية؟\n\n" + title,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }

        QStringList args;
        args << "-u" << rm.edlScript();
        args.append(opArgs);
        QString loader = edlLoaderPathInput->text().trimmed();
        if (!loader.isEmpty() && QFile::exists(loader)) {
            args << ("--loader=" + loader);
        }
        launchAsyncProcess(rm.pythonExe(), args, QFileInfo(rm.edlScript()).absolutePath(), title);
    }

    QWidget* createQualcommEdlTab() {
        QWidget *w = new QWidget(this);
        QVBoxLayout *lay = new QVBoxLayout(w);
        lay->setSpacing(10);

        QGridLayout *matchGrid = new QGridLayout();
        edlHwidInput = new QLineEdit(w);
        edlHwidInput->setPlaceholderText("HW_ID (16 خانة، مثال: 000bf0e100000000)");
        edlPkHashInput = new QLineEdit(w);
        edlPkHashInput->setPlaceholderText("PK_HASH[:8] (أول 16 خانة)");
        edlModelInput = new QLineEdit(w);
        edlModelInput->setPlaceholderText("أو كود الموديل (مثال: PD1818)");

        QPushButton *matchLoaderBtn = new QPushButton("🎯 مطابقة تلقائية من فهرس اللودرات", w);
        matchLoaderBtn->setProperty("class", "ActionBtn");
        connect(matchLoaderBtn, &QPushButton::clicked, this, [this]() {
            auto res = LabRuntimeManager::instance().findMatchingQualcommLoader(
                edlHwidInput->text(), edlPkHashInput->text(), edlModelInput->text());
            if (res.found) {
                if (!res.localPath.isEmpty()) edlLoaderPathInput->setText(res.localPath);
                edlMatchInfoLbl->setText(QString("✔ %1 | الملف: %2 | الشركة: %3 | الذاكرة: %4")
                                             .arg(res.matchReason, res.filename, res.vendor, res.memory));
                edlMatchInfoLbl->setStyleSheet("color: #6DD58C; font-weight: bold;");
                logMsg("✔ تم العثور على لودر مطابق: " + res.filename + " (" + res.matchReason + ")", "SUCCESS");
            } else {
                edlMatchInfoLbl->setText("⚠ لم يتم العثور على لودر مطابق في loaders_index.json.");
                edlMatchInfoLbl->setStyleSheet("color: #FCD34D; font-weight: bold;");
            }
        });

        matchGrid->addWidget(edlHwidInput, 0, 0);
        matchGrid->addWidget(edlPkHashInput, 0, 1);
        matchGrid->addWidget(edlModelInput, 0, 2);
        matchGrid->addWidget(matchLoaderBtn, 0, 3);
        lay->addLayout(matchGrid);

        edlMatchInfoLbl = new QLabel("ℹ️ أدخل HW_ID/PK_HASH أو الموديل للمطابقة الفورية من فهرس اللودرات.", w);
        edlMatchInfoLbl->setStyleSheet("color: #A8C7FA; font-size: 12px;");
        lay->addWidget(edlMatchInfoLbl);

        QHBoxLayout *ldrRow = new QHBoxLayout();
        edlLoaderPathInput = new QLineEdit(w);
        edlLoaderPathInput->setPlaceholderText("مسار ملف Firehose Loader (.bin / .elf / .mbn)...");
        QPushButton *browseLdr = new QPushButton("📂 اختيار اللودر", w);
        browseLdr->setProperty("class", "SecondaryBtn");
        connect(browseLdr, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف Firehose Loader",
                                                     LabRuntimeManager::instance().qualcommLoadersDir(),
                                                     "Firehose Loaders (*.bin *.elf *.mbn);;All (*.*)");
            if (!f.isEmpty()) edlLoaderPathInput->setText(f);
        });
        ldrRow->addWidget(new QLabel("ملف اللودر:", w));
        ldrRow->addWidget(edlLoaderPathInput, 1);
        ldrRow->addWidget(browseLdr);
        lay->addLayout(ldrRow);

        QHBoxLayout *opsRow = new QHBoxLayout();
        QPushButton *btnEdlGpt = new QPushButton("📋 قراءة GPT (printgpt)", w);
        btnEdlGpt->setProperty("class", "ActionBtn");
        connect(btnEdlGpt, &QPushButton::clicked, this, [this]() {
            runEdlOp({"printgpt"}, "قراءة جدول أقسام Qualcomm (EDL 9008)");
        });

        QPushButton *btnEdlEfs = new QPushButton("💾 سحب EFS (modemst1/modemst2/fsg)", w);
        btnEdlEfs->setProperty("class", "SecondaryBtn");
        connect(btnEdlEfs, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString outDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/QCOM_EFS_" + ts;
            QDir().mkpath(outDir);
            runEdlOp({"r", "modemst1,modemst2,fsg",
                      outDir + "/modemst1.bin," + outDir + "/modemst2.bin," + outDir + "/fsg.bin"},
                     "سحب احتياطي لأقسام الشبكة EFS إلى " + outDir);
        });

        QPushButton *btnEdlFrp = new QPushButton("🔓 مسح FRP (e frp)", w);
        btnEdlFrp->setProperty("class", "DangerBtn");
        connect(btnEdlFrp, &QPushButton::clicked, this, [this]() {
            runEdlOp({"e", "frp"}, "مسح قسم الحماية FRP عبر EDL 9008", true);
        });

        QPushButton *btnEdlReset = new QPushButton("🔄 إعادة تشغيل الهاتف (reset)", w);
        btnEdlReset->setProperty("class", "SecondaryBtn");
        connect(btnEdlReset, &QPushButton::clicked, this, [this]() {
            runEdlOp({"reset"}, "إعادة تشغيل الجهاز والخروج من وضع EDL");
        });

        opsRow->addWidget(btnEdlGpt);
        opsRow->addWidget(btnEdlEfs);
        opsRow->addWidget(btnEdlFrp);
        opsRow->addWidget(btnEdlReset);
        opsRow->addStretch();
        lay->addLayout(opsRow);

        QHBoxLayout *edlCmdRow = new QHBoxLayout();
        edlCustomCmdInput = new QLineEdit(w);
        edlCustomCmdInput->setPlaceholderText("أمر edl حر (مثال: r boot boot.img)...");
        QPushButton *runEdlCustomBtn = new QPushButton("▶️ تنفيذ EDL", w);
        runEdlCustomBtn->setProperty("class", "ActionBtn");
        auto doEdlCustom = [this]() {
            QString txt = edlCustomCmdInput->text().trimmed();
            if (txt.isEmpty()) return;
            runEdlOp(QProcess::splitCommand(txt), "أمر EDL مخصص: " + txt);
        };
        connect(runEdlCustomBtn, &QPushButton::clicked, this, doEdlCustom);
        connect(edlCustomCmdInput, &QLineEdit::returnPressed, this, doEdlCustom);

        edlCmdRow->addWidget(edlCustomCmdInput, 1);
        edlCmdRow->addWidget(runEdlCustomBtn);
        lay->addLayout(edlCmdRow);

        lay->addStretch();
        return w;
    }

    // =========================================================================
    // 3. تبويب استوديو الرومات (payload_dumper + abe.jar)
    // =========================================================================
    QWidget* createRomAndAbeTab() {
        QWidget *w = new QWidget(this);
        QVBoxLayout *lay = new QVBoxLayout(w);
        lay->setSpacing(10);

        QLabel *secA = new QLabel("1️⃣ استخراج ملفات النظام من payload.bin (Full + Incremental OTA):", w);
        secA->setStyleSheet("color: #A8C7FA; font-weight: bold; font-size: 13px;");
        lay->addWidget(secA);

        QHBoxLayout *pRow1 = new QHBoxLayout();
        payloadFileInput = new QLineEdit(w);
        payloadFileInput->setPlaceholderText("مسار ملف payload.bin...");
        QPushButton *bPay = new QPushButton("📂 payload.bin", w);
        bPay->setProperty("class", "SecondaryBtn");
        connect(bPay, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف payload.bin", "", "Payload (*.bin);;All (*.*)");
            if (!f.isEmpty()) payloadFileInput->setText(f);
        });

        payloadOutDirInput = new QLineEdit(LabRuntimeManager::instance().workspacesDir() + "/Extracted_Payloads", w);
        QPushButton *bOut = new QPushButton("📂 مجلد الإخراج", w);
        bOut->setProperty("class", "SecondaryBtn");
        connect(bOut, &QPushButton::clicked, this, [this]() {
            QString d = QFileDialog::getExistingDirectory(this, "اختر مجلد الاستخراج", payloadOutDirInput->text());
            if (!d.isEmpty()) payloadOutDirInput->setText(d);
        });

        pRow1->addWidget(payloadFileInput, 2);
        pRow1->addWidget(bPay);
        pRow1->addWidget(payloadOutDirInput, 2);
        pRow1->addWidget(bOut);
        lay->addLayout(pRow1);

        QHBoxLayout *pRow2 = new QHBoxLayout();
        payloadPartsInput = new QLineEdit("boot,init_boot,vbmeta,vendor_boot", w);
        payloadOldDirInput = new QLineEdit(w);
        payloadOldDirInput->setPlaceholderText("مجلد old (اختياري لـ --diff)...");

        QPushButton *runPayloadBtn = new QPushButton("⚙️ استخراج الآن (payload_dumper)", w);
        runPayloadBtn->setProperty("class", "ActionBtn");
        connect(runPayloadBtn, &QPushButton::clicked, this, [this]() {
            auto &rm = LabRuntimeManager::instance();
            if (rm.payloadDumperScript().isEmpty()) {
                QMessageBox::warning(this, "محرك مفقود", "لم يتم العثور على Engines/payload_dumper/payload_dumper.py");
                return;
            }
            QString payFile = payloadFileInput->text().trimmed();
            QString outDir = payloadOutDirInput->text().trimmed();
            if (payFile.isEmpty() || !QFile::exists(payFile)) {
                QMessageBox::warning(this, "تنبيه", "يرجى اختيار ملف payload.bin صالح أولاً!");
                return;
            }
            QDir().mkpath(outDir);

            QStringList args = {"-u", rm.payloadDumperScript(), "--out", outDir};
            QString parts = payloadPartsInput->text().trimmed();
            if (!parts.isEmpty()) args << "--images" << parts;
            QString oldDir = payloadOldDirInput->text().trimmed();
            if (!oldDir.isEmpty() && QDir(oldDir).exists()) {
                args << "--diff" << "--old" << oldDir;
            }
            args << payFile;

            launchAsyncProcess(rm.pythonExe(), args, QFileInfo(rm.payloadDumperScript()).absolutePath(),
                               "استخراج أقسام payload.bin إلى " + outDir);
        });

        pRow2->addWidget(new QLabel("الأقسام:", w));
        pRow2->addWidget(payloadPartsInput, 2);
        pRow2->addWidget(payloadOldDirInput, 2);
        pRow2->addWidget(runPayloadBtn);
        lay->addLayout(pRow2);

        QLabel *secB = new QLabel("2️⃣ فك وحزم ملفات (.ab) المشفرة بكلمة مرور عبر Java (abe.jar):", w);
        secB->setStyleSheet("color: #FCD34D; font-weight: bold; font-size: 13px; margin-top: 8px;");
        lay->addWidget(secB);

        QHBoxLayout *aRow1 = new QHBoxLayout();
        abeInputFile = new QLineEdit(w);
        abeInputFile->setPlaceholderText("الملف المصدر (.ab أو .tar)...");
        QPushButton *bAbeIn = new QPushButton("📂 مصدر", w);
        bAbeIn->setProperty("class", "SecondaryBtn");
        connect(bAbeIn, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف .ab أو .tar", "", "Backups (*.ab *.tar);;All (*.*)");
            if (!f.isEmpty()) {
                abeInputFile->setText(f);
                if (f.endsWith(".ab", Qt::CaseInsensitive)) abeOutputFile->setText(f.left(f.size() - 3) + ".tar");
                else if (f.endsWith(".tar", Qt::CaseInsensitive)) abeOutputFile->setText(f.left(f.size() - 4) + ".ab");
            }
        });

        abeOutputFile = new QLineEdit(w);
        abeOutputFile->setPlaceholderText("الملف الناتج (.tar أو .ab)...");

        abePasswordInput = new QLineEdit(w);
        abePasswordInput->setEchoMode(QLineEdit::Password);
        abePasswordInput->setPlaceholderText("كلمة المرور (إن كان مشفراً)");
        abePasswordInput->setFixedWidth(180);

        aRow1->addWidget(abeInputFile, 2);
        aRow1->addWidget(bAbeIn);
        aRow1->addWidget(abeOutputFile, 2);
        aRow1->addWidget(abePasswordInput);
        lay->addLayout(aRow1);

        QHBoxLayout *aRow2 = new QHBoxLayout();
        auto runAbe = [this](const QString &mode) {
            auto &rm = LabRuntimeManager::instance();
            if (rm.abeJar().isEmpty()) {
                QMessageBox::warning(this, "ملف مفقود", "لم يتم العثور على Binaries/abe.jar!");
                return;
            }
            QString inF = abeInputFile->text().trimmed();
            QString outF = abeOutputFile->text().trimmed();
            if (inF.isEmpty() || outF.isEmpty()) {
                QMessageBox::warning(this, "تنبيه", "يرجى تحديد الملف المصدر والناتج أولاً!");
                return;
            }
            QStringList args = {"-jar", rm.abeJar(), mode, inF, outF};
            QString pwd = abePasswordInput->text();
            if (!pwd.isEmpty()) args << pwd;
            launchAsyncProcess(rm.javaExe(), args, QFileInfo(outF).absolutePath(), "ABE " + mode);
        };

        QPushButton *btnAbeUnpack = new QPushButton("🔓 فك التشفير إلى .tar (abe unpack)", w);
        btnAbeUnpack->setProperty("class", "ActionBtn");
        connect(btnAbeUnpack, &QPushButton::clicked, this, [=]() { runAbe("unpack"); });

        QPushButton *btnAbePack = new QPushButton("🔒 حزم وتشفير إلى .ab (abe pack)", w);
        btnAbePack->setProperty("class", "SecondaryBtn");
        connect(btnAbePack, &QPushButton::clicked, this, [=]() { runAbe("pack"); });

        aRow2->addWidget(btnAbeUnpack);
        aRow2->addWidget(btnAbePack);
        aRow2->addStretch();
        lay->addLayout(aRow2);

        lay->addStretch();
        return w;
    }
};