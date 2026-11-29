#pragma once

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QTextEdit>
#include <QCheckBox>
#include <QMessageBox>
#include <QSettings>
#include <QProcess>
#include <QTimer>
#include <QFileInfo>
#include <QDir>
#include <QCoreApplication>
#include <QAbstractNativeEventFilter>
#include <QDateTime>
#include <QRegularExpression>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbt.h>

// مراقب أحداث توصيل وفصل أجهزة USB/COM/MTP الفوري في ويندوز (متوافق مع Qt 6)
class UsbHotPlugWatcher : public QAbstractNativeEventFilter {
public:
    explicit UsbHotPlugWatcher(std::function<void()> onChange)
        : m_onChange(std::move(onChange)) {}

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override {
        Q_UNUSED(result);
        if (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") {
            MSG *msg = static_cast<MSG*>(message);
            if (msg && msg->message == WM_DEVICECHANGE) {
                if (msg->wParam == DBT_DEVNODES_CHANGED ||
                    msg->wParam == DBT_DEVICEARRIVAL ||
                    msg->wParam == DBT_DEVICEREMOVECOMPLETE) {
                    if (m_onChange) m_onChange();
                }
            }
        }
        return false;
    }

private:
    std::function<void()> m_onChange;
};

class AiRepairAgentPage : public QWidget {
    Q_OBJECT

public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    enum class RiskLevel {
        SafeRead,           // مستوى 1: فحص وقراءة فقط
        ModerateRepair,     // مستوى 2: إصلاح آمن قابل للتراجع
        CriticalDestructive // مستوى 3: مسح أو تفليش أو تغيير جذري
    };

    struct PendingToolCall {
        QString name;
        QJsonObject args;
        QString reason;
        RiskLevel risk;
    };

    AiRepairAgentPage(const QString &adbExePath, LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_adbPath(adbExePath), m_logger(std::move(logger)) {
        m_net = new QNetworkAccessManager(this);
        buildUi();
        loadSettings();
        setupUsbHotPlugDetection();
    }

    ~AiRepairAgentPage() override {
        if (m_usbWatcher && QCoreApplication::instance()) {
            QCoreApplication::instance()->removeNativeEventFilter(m_usbWatcher);
        }
        delete m_usbWatcher;
    }

private:
    QString m_adbPath;
    LogCallback m_logger;
    QNetworkAccessManager *m_net = nullptr;

    // مراقبة توصيل الهاتف التلقائية
    UsbHotPlugWatcher *m_usbWatcher = nullptr;
    QTimer *m_plugDebounceTimer = nullptr;
    bool m_bgScanRunning = false;
    QString m_lastDetectedSignature;
    QString m_lastLiveSnapshot;

    // عناصر الواجهة
    QLineEdit *apiKeyInput = nullptr;
    QComboBox *modelCombo = nullptr;
    QComboBox *modeCombo = nullptr;
    QCheckBox *chkAutoDiagnoseOnPlug = nullptr;
    QLabel *agentStatusBadge = nullptr;
    QLabel *livePortBanner = nullptr;
    QTextEdit *chatView = nullptr;
    QLineEdit *userPromptInput = nullptr;
    QPushButton *sendBtn = nullptr;
    QPushButton *autoScanFixBtn = nullptr;
    QPushButton *stopLoopBtn = nullptr;

    // بطاقة الموافقة الأمنية
    QFrame *approvalCard = nullptr;
    QLabel *approvalTitleLbl = nullptr;
    QLabel *approvalCmdLbl = nullptr;
    QLabel *approvalReasonLbl = nullptr;

    // حالة حلقة الوكيل (ReAct Loop)
    QJsonArray m_history;
    QList<PendingToolCall> m_pendingCalls;
    QJsonArray m_collectedResponses;
    bool m_isRunning = false;
    bool m_waitingApproval = false;
    int m_loopStepCount = 0;
    const int kMaxLoopSteps = 12;

    void logToMain(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[AI-Agent] " + msg, level);
    }

    QString getFastbootPath() const {
        QString adbDir = QFileInfo(m_adbPath).absolutePath();
        QString fb1 = adbDir + "/fastboot.exe";
        if (QFile::exists(fb1)) return fb1;
        QString fb2 = QCoreApplication::applicationDirPath() + "/frp_vivo/fastboot.exe";
        if (QFile::exists(fb2)) return fb2;
        return "fastboot";
    }

    QString getDevconPath() const {
        QString appDir = QCoreApplication::applicationDirPath();
        QStringList paths = {
            appDir + "/Binaries/devcon-x64.exe",
            appDir + "/devcon-x64.exe",
            appDir + "/devcon.exe"
        };
        for (const QString &p : paths) {
            if (QFile::exists(p)) return p;
        }
        return QString();
    }

    // --- بناء الواجهة ---
    void buildUi() {
        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);

        QFrame *card = new QFrame(this);
        card->setObjectName("Card");
        QVBoxLayout *layout = new QVBoxLayout(card);
        layout->setContentsMargins(20, 14, 20, 14);
        layout->setSpacing(9);

        // 1. الشريط العلوي
        QHBoxLayout *headerRow = new QHBoxLayout();
        QLabel *title = new QLabel("🤖 مهندس الصيانة الذكي (MTP / COM USB / ADB / Fastboot / BROM / EDL)", card);
        title->setStyleSheet("font-size: 15px; font-weight: bold; color: #E3E3E3;");

        agentStatusBadge = new QLabel("● جاهز للفحص والإصلاح", card);
        agentStatusBadge->setStyleSheet("background-color: #131314; color: #6DD58C; border: 1px solid #282A2C; border-radius: 12px; padding: 5px 12px; font-size: 12px; font-weight: bold;");

        headerRow->addWidget(title);
        headerRow->addStretch();
        headerRow->addWidget(agentStatusBadge);
        layout->addLayout(headerRow);

        // 2. شريط الكشف الفوري عن الهاتف المشبوك حالياً + خيار التشغيل التلقائي فور التوصيل
        QHBoxLayout *liveRow = new QHBoxLayout();
        livePortBanner = new QLabel("🔌 بانتظار شبك الهاتف عبر USB (يتم الرصد تلقائياً لأوضاع MTP و COM و ADB و Fastboot و BROM و EDL)...", card);
        livePortBanner->setStyleSheet("background-color: #131314; color: #A8C7FA; border: 1px solid #282A2C; border-radius: 8px; padding: 7px 12px; font-size: 12px; font-weight: bold;");

        chkAutoDiagnoseOnPlug = new QCheckBox("⚡ فحص وتشخيص تلقائي بالوكيل فور شبك الهاتف", card);
        chkAutoDiagnoseOnPlug->setStyleSheet("color: #FCD34D; font-weight: bold; font-size: 12px;");
        chkAutoDiagnoseOnPlug->setChecked(false);

        liveRow->addWidget(livePortBanner, 1);
        liveRow->addWidget(chkAutoDiagnoseOnPlug);
        layout->addLayout(liveRow);

        // 3. إعدادات Gemini ووضع الحماية
        QHBoxLayout *cfgRow = new QHBoxLayout();
        apiKeyInput = new QLineEdit(card);
        apiKeyInput->setEchoMode(QLineEdit::Password);
        apiKeyInput->setPlaceholderText("أدخل مفتاح Gemini API...");

        modelCombo = new QComboBox(card);
        modelCombo->setEditable(true);
        modelCombo->addItems({"gemini-2.5-flash", "gemini-2.5-pro", "gemini-2.0-flash"});
        modelCombo->setFixedWidth(155);

        modeCombo = new QComboBox(card);
        modeCombo->addItems({
            "🛡️ إشراف كامل (موافقة قبل كل إصلاح)",
            "⚡ إصلاح ذكي تلقائي (تأكيد للحرج فقط)"
        });
        modeCombo->setCurrentIndex(1);
        modeCombo->setFixedWidth(240);

        QPushButton *saveCfgBtn = new QPushButton("💾 حفظ", card);
        saveCfgBtn->setProperty("class", "SecondaryBtn");
        connect(saveCfgBtn, &QPushButton::clicked, this, [=]() {
            saveSettings();
            appendChat("النظام", "✔ تم حفظ إعدادات الوكيل وميزة الرصد التلقائي.", "#6DD58C");
        });

        QPushButton *resetChatBtn = new QPushButton("🧹 جلسة جديدة", card);
        resetChatBtn->setProperty("class", "SecondaryBtn");
        connect(resetChatBtn, &QPushButton::clicked, this, [=]() {
            stopAgentLoop();
            m_history = QJsonArray();
            chatView->clear();
            appendChat("الوكيل", "جلسة جديدة جاهزة! اشبك الهاتف بأي وضع (MTP / COM USB / ADB / Fastboot / BROM / EDL) واشرح العطل.", "#A8C7FA");
        });

        cfgRow->addWidget(new QLabel("المفتاح:", card));
        cfgRow->addWidget(apiKeyInput, 2);
        cfgRow->addWidget(new QLabel("النموذج:", card));
        cfgRow->addWidget(modelCombo);
        cfgRow->addWidget(modeCombo);
        cfgRow->addWidget(saveCfgBtn);
        cfgRow->addWidget(resetChatBtn);
        layout->addLayout(cfgRow);

        // 4. نافذة المحادثة والتشخيص
        chatView = new QTextEdit(card);
        chatView->setReadOnly(true);
        chatView->document()->setDocumentMargin(12);
        chatView->setStyleSheet(R"(
            QTextEdit {
                background-color: #131314;
                color: #E3E3E3;
                border: 1px solid #282A2C;
                border-radius: 12px;
                font-family: 'IBM Plex Sans Arabic', 'Segoe UI', sans-serif;
                font-size: 13px;
                padding: 0px;
            }
        )");
        layout->addWidget(chatView, 1);

        // 5. بطاقة الموافقة الأمنية
        approvalCard = new QFrame(card);
        approvalCard->setVisible(false);
        approvalCard->setStyleSheet("QFrame { background-color: #2B1D1D; border: 1px solid #F2B8B5; border-radius: 10px; }");
        QVBoxLayout *appLayout = new QVBoxLayout(approvalCard);
        appLayout->setContentsMargins(14, 10, 14, 10);
        appLayout->setSpacing(6);

        approvalTitleLbl = new QLabel("⚠️ إجراء إصلاح يتطلب موافقتك:", approvalCard);
        approvalTitleLbl->setStyleSheet("color: #F2B8B5; font-size: 13px; font-weight: bold; border: none;");
        approvalCmdLbl = new QLabel("", approvalCard);
        approvalCmdLbl->setWordWrap(true);
        approvalCmdLbl->setStyleSheet("background-color: #131314; color: #FCD34D; font-family: 'Consolas', monospace; padding: 8px; border-radius: 6px; border: none;");
        approvalReasonLbl = new QLabel("", approvalCard);
        approvalReasonLbl->setWordWrap(true);
        approvalReasonLbl->setStyleSheet("color: #E3E3E3; font-size: 12px; border: none;");

        QHBoxLayout *appBtns = new QHBoxLayout();
        QPushButton *approveBtn = new QPushButton("✅ موافقة وتنفيذ الإصلاح", approvalCard);
        approveBtn->setProperty("class", "ActionBtn");
        connect(approveBtn, &QPushButton::clicked, this, &AiRepairAgentPage::onUserApprovedTool);

        QPushButton *rejectBtn = new QPushButton("❌ رفض وطلب بديل آمن", approvalCard);
        rejectBtn->setProperty("class", "DangerBtn");
        connect(rejectBtn, &QPushButton::clicked, this, &AiRepairAgentPage::onUserRejectedTool);

        appBtns->addWidget(approveBtn);
        appBtns->addWidget(rejectBtn);
        appBtns->addStretch();

        appLayout->addWidget(approvalTitleLbl);
        appLayout->addWidget(approvalCmdLbl);
        appLayout->addWidget(approvalReasonLbl);
        appLayout->addLayout(appBtns);
        layout->addWidget(approvalCard);

        // 6. أزرار الاختصارات السريعة
        QHBoxLayout *quickRow = new QHBoxLayout();
        autoScanFixBtn = new QPushButton("📡 مسح شامل (MTP + COM + ADB + Fastboot)", card);
        autoScanFixBtn->setProperty("class", "SecondaryBtn");
        connect(autoScanFixBtn, &QPushButton::clicked, this, [=]() {
            startUserRequest("قم بمسح جميع منافذ الهاتف المتصل الآن (MTP و COM USB و ADB و Fastboot و BROM/EDL)، اقرأ كامل المعلومات المتاحة حسب وضعه الحالي، واكتشف أي خلل أو تعارض تعريفات مع خطة الإصلاح.");
        });

        QPushButton *mtpComBtn = new QPushButton("📱 فحص وضع MTP و COM Modem", card);
        mtpComBtn->setProperty("class", "SecondaryBtn");
        connect(mtpComBtn, &QPushButton::clicked, this, [=]() {
            startUserRequest("افحص الهاتف عبر وضع MTP ومنفذ COM USB المرافق له (استخدم inspect_mtp_device و probe_com_port_info)، اقرأ بيانات الموديل والنظام والتعريفات، وتحقق من وجود أي عطل أو قفل.");
        });

        QPushButton *bootloopBtn = new QPushButton("🔄 إصلاح Bootloop / الإقلاع", card);
        bootloopBtn->setProperty("class", "SecondaryBtn");
        connect(bootloopBtn, &QPushButton::clicked, this, [=]() {
            startUserRequest("الهاتف يعاني من تعليق على الشعار (Bootloop) أو مشكلة إقلاع. افحص وضعه الحالي وحالة الـ Slot وسجل الأخطاء ثم نفّذ خطوات الإصلاح بأمان.");
        });

        stopLoopBtn = new QPushButton("⏹ إيقاف الوكيل", card);
        stopLoopBtn->setProperty("class", "DangerBtn");
        stopLoopBtn->setEnabled(false);
        connect(stopLoopBtn, &QPushButton::clicked, this, &AiRepairAgentPage::stopAgentLoop);

        quickRow->addWidget(autoScanFixBtn);
        quickRow->addWidget(mtpComBtn);
        quickRow->addWidget(bootloopBtn);
        quickRow->addStretch();
        quickRow->addWidget(stopLoopBtn);
        layout->addLayout(quickRow);

        // 7. سطر إدخال وصف المشكلة
        QHBoxLayout *inputRow = new QHBoxLayout();
        userPromptInput = new QLineEdit(card);
        userPromptInput->setPlaceholderText("اشرح المشكلة الحاصلة في الهاتف (أو اشبك الهاتف مباشرة وفعّل الفحص التلقائي بالأعلى)...");

        sendBtn = new QPushButton("🚀 فحص وإصلاح", card);
        sendBtn->setProperty("class", "ActionBtn");

        auto sendAction = [=]() {
            QString txt = userPromptInput->text().trimmed();
            if (txt.isEmpty()) return;
            userPromptInput->clear();
            startUserRequest(txt);
        };
        connect(sendBtn, &QPushButton::clicked, this, sendAction);
        connect(userPromptInput, &QLineEdit::returnPressed, this, sendAction);

        inputRow->addWidget(userPromptInput, 1);
        inputRow->addWidget(sendBtn);
        layout->addLayout(inputRow);

        outer->addWidget(card);
        appendChat("الوكيل", "مرحباً! تم تفعيل الرصد التلقائي لأوضاع (MTP / COM USB / ADB / Fastboot / BROM / EDL). اشبك الهاتف وسيتم التعرف عليه فوراً، ويمكنك تفعيل خيار الفحص التلقائي بالأعلى ليبدأ الوكيل بالتشخيص لحظة التوصيل.", "#A8C7FA");
    }

    // --- إعداد مراقب توصيل USB التلقائي ---
    void setupUsbHotPlugDetection() {
        m_plugDebounceTimer = new QTimer(this);
        m_plugDebounceTimer->setSingleShot(true);
        m_plugDebounceTimer->setInterval(1500); // انتظار 1.5 ثانية لاكتمال تعريف الويندوز للمنفذ
        connect(m_plugDebounceTimer, &QTimer::timeout, this, &AiRepairAgentPage::runAsyncHotPlugScan);

        m_usbWatcher = new UsbHotPlugWatcher([this]() {
            QMetaObject::invokeMethod(this, [this]() {
                m_plugDebounceTimer->start();
            }, Qt::QueuedConnection);
        });

        if (QCoreApplication::instance()) {
            QCoreApplication::instance()->installNativeEventFilter(m_usbWatcher);
        }

        // فحص أولي غير محجوب عند فتح الأداة
        QTimer::singleShot(1200, this, &AiRepairAgentPage::runAsyncHotPlugScan);
    }

    // فحص خلفي غير محجوب للواجهة عند شبك أو فصل الهاتف
    void runAsyncHotPlugScan() {
        if (m_bgScanRunning) return;
        m_bgScanRunning = true;

        QString psScript = R"(
$items = Get-CimInstance Win32_PnPEntity | Where-Object {
    $_.PNPClass -in @('Ports','Modem','WPD','AndroidUsbDeviceClass','USBDevice') -or
    $_.Name -match 'COM\d+|MTP|ADB|Fastboot|Qualcomm|9008|MediaTek|MTK|PreLoader|BROM|Samsung|Vivo|Xiaomi|Android|Spreadtrum|Unisoc'
}
foreach ($d in $items) {
    $cls = if ($d.PNPClass) { $d.PNPClass } else { 'USB' }
    Write-Output "$cls|$($d.Name)|$($d.DeviceID)|ERR=$($d.ConfigManagerErrorCode)"
}
)";
        QProcess *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [=](int, QProcess::ExitStatus) {
            m_bgScanRunning = false;
            QString raw = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
            proc->deleteLater();

            QStringList detectedTags;
            QStringList phoneLines;
            for (const QString &line : raw.split('\n', Qt::SkipEmptyParts)) {
                QString l = line.trimmed();
                // تجاهل منافذ COM الأساسية للوحة الأم (ACPI/PNP0501)
                if (l.contains("ACPI\\PNP0501", Qt::CaseInsensitive)) continue;
                phoneLines << l;

                QString u = l.toUpper();
                if (u.contains("VID_05C6&PID_9008") || u.contains("9008")) detectedTags << "Qualcomm EDL 9008";
                else if (u.contains("VID_0E8D&PID_0003") || u.contains("BROM")) detectedTags << "MTK BROM";
                else if (u.contains("VID_0E8D&PID_2000") || u.contains("PRELOADER")) detectedTags << "MTK Preloader";
                else if (u.contains("VID_1782") || u.contains("UNISOC") || u.contains("SPREADTRUM")) detectedTags << "Unisoc/SPD";
                else if (u.startsWith("WPD|") || u.contains("MTP")) detectedTags << "MTP";
                else if (u.contains("ADB")) detectedTags << "ADB";
                else if (u.contains("FASTBOOT") || u.contains("BOOTLOADER")) detectedTags << "Fastboot";
                else if (u.startsWith("MODEM|") || u.contains("COM")) detectedTags << "COM USB";
            }

            detectedTags.removeDuplicates();
            QString newSig = phoneLines.join(";");
            bool isNewPlugEvent = (!newSig.isEmpty() && newSig != m_lastDetectedSignature);
            m_lastDetectedSignature = newSig;
            m_lastLiveSnapshot = phoneLines.join("\n");

            if (phoneLines.isEmpty()) {
                livePortBanner->setText("🔌 لا يوجد هاتف متصل حالياً عبر USB — اشبك الهاتف بأي وضع للرصد التلقائي.");
                livePortBanner->setStyleSheet("background-color: #131314; color: #8E918F; border: 1px solid #282A2C; border-radius: 8px; padding: 7px 12px; font-size: 12px;");
                return;
            }

            QString modesSummary = detectedTags.isEmpty() ? "جهاز USB" : detectedTags.join(" + ");
            livePortBanner->setText("🟢 تم رصد هاتف متصل الآن [" + modesSummary + "] (" + QString::number(phoneLines.size()) + " واجهة نشطة)");
            livePortBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border: 1px solid #28A745; border-radius: 8px; padding: 7px 12px; font-size: 12px; font-weight: bold;");

            if (isNewPlugEvent) {
                logToMain("تم رصد توصيل هاتف جديد تلقائياً: [" + modesSummary + "]", "SUCCESS");
                if (chkAutoDiagnoseOnPlug->isChecked() && !m_isRunning && !apiKeyInput->text().trimmed().isEmpty()) {
                    appendChat("رادار USB الفوري ⚡", "تم توصيل هاتف جديد في وضع: [" + modesSummary + "]. جاري بدء الفحص التلقائي عبر الوكيل...", "#6DD58C");
                    startUserRequest("تم للتو شبك هاتف جديد بالكمبيوتر (الوضع المرصود مبدئياً: " + modesSummary + "). قم بفحصه فوراً عبر الأدوات المناسبة لوضعه (MTP / COM / ADB / Fastboot)، اقرأ كامل تفاصيله وحالة تعريفاته، وأخبرني بحالته وما إذا كان به أي خلل يحتاج إصلاحاً.");
                }
            }
        });
        proc->start("powershell", {"-NoProfile", "-Command", psScript});
    }

    void loadSettings() {
        QSettings s("AbdullahTool", "ProAI");
        apiKeyInput->setText(s.value("gemini_api_key", "").toString());
        modelCombo->setCurrentText(s.value("gemini_model", "gemini-2.5-flash").toString());
        modeCombo->setCurrentIndex(s.value("repair_mode", 1).toInt());
        chkAutoDiagnoseOnPlug->setChecked(s.value("auto_diagnose_on_plug", false).toBool());
    }

    void saveSettings() {
        QSettings s("AbdullahTool", "ProAI");
        s.setValue("gemini_api_key", apiKeyInput->text().trimmed());
        s.setValue("gemini_model", modelCombo->currentText().trimmed());
        s.setValue("repair_mode", modeCombo->currentIndex());
        s.setValue("auto_diagnose_on_plug", chkAutoDiagnoseOnPlug->isChecked());
    }

    void appendChat(const QString &sender, const QString &text, const QString &accentColor) {
        QString timeStr = QDateTime::currentDateTime().toString("HH:mm:ss");
        QString safeHtml = text.toHtmlEscaped().replace("\n", "<br>");
        QString block = QString(
            "<div style='margin-bottom:10px; padding:8px 12px; background-color:#1E1F20; border-right:3px solid %1; border-radius:8px;'>"
            "<div style='color:%1; font-weight:bold; font-size:12px; margin-bottom:4px;'>%2 <span style='color:#8E918F; font-weight:normal;'>[%3]</span></div>"
            "<div style='color:#E3E3E3; line-height:1.55;'>%4</div>"
            "</div>"
        ).arg(accentColor, sender.toHtmlEscaped(), timeStr, safeHtml);

        chatView->append(block);
        chatView->moveCursor(QTextCursor::End);
        chatView->ensureCursorVisible();
    }

    void setBusyState(bool busy, const QString &statusText) {
        m_isRunning = busy;
        sendBtn->setEnabled(!busy);
        autoScanFixBtn->setEnabled(!busy);
        stopLoopBtn->setEnabled(busy);
        agentStatusBadge->setText(statusText);
        agentStatusBadge->setStyleSheet(busy
            ? "background-color: #3C2F19; color: #FCD34D; border-radius: 12px; padding: 5px 12px; font-size: 12px; font-weight: bold;"
            : "background-color: #0F5223; color: #6DD58C; border-radius: 12px; padding: 5px 12px; font-size: 12px; font-weight: bold;");
    }

    void stopAgentLoop() {
        m_pendingCalls.clear();
        m_collectedResponses = QJsonArray();
        m_waitingApproval = false;
        approvalCard->setVisible(false);
        setBusyState(false, "● متوقف / جاهز");
    }

    // --- محرك تصنيف الخطورة في C++ ---
    RiskLevel classifyCommandRisk(const QString &toolName, const QJsonObject &args) const {
        if (toolName == "scan_device_interfaces" ||
            toolName == "inspect_mtp_device" ||
            toolName == "probe_com_port_info") {
            return RiskLevel::SafeRead;
        }

        QString cmd;
        if (toolName == "run_adb_command") cmd = args.value("args").toString().toLower().trimmed();
        else if (toolName == "run_fastboot_command") cmd = args.value("args").toString().toLower().trimmed();
        else if (toolName == "send_serial_at_command") cmd = args.value("command").toString().toLower().trimmed();
        else if (toolName == "manage_usb_driver") {
            return (args.value("action").toString().toLower() == "list") ? RiskLevel::SafeRead : RiskLevel::ModerateRepair;
        }

        static const QStringList criticalKeywords = {
            "erase", "format", "flash", "flashing unlock", "oem unlock", "oem lock",
            "rm -rf", "rm -r", "dd ", "wipe", "uninstall", "factory", "nvram",
            "efs", "persist", "frp", "at+fus", "at+cfun=1,1"
        };
        for (const QString &kw : criticalKeywords) {
            if (cmd.contains(kw)) return RiskLevel::CriticalDestructive;
        }

        if (toolName == "run_adb_command") {
            static const QStringList readOnlyPrefixes = {
                "devices", "get-state", "get-serialno",
                "shell getprop", "shell dumpsys", "shell df", "shell ls",
                "shell cat /proc/", "shell pm list", "shell pm path",
                "shell logcat -d", "shell settings get", "shell settings list",
                "shell ip ", "shell uname", "shell whoami", "shell id"
            };
            for (const QString &p : readOnlyPrefixes) {
                if (cmd.startsWith(p)) return RiskLevel::SafeRead;
            }
            return RiskLevel::ModerateRepair;
        }

        if (toolName == "run_fastboot_command") {
            if (cmd.startsWith("devices") || cmd.startsWith("getvar") || cmd == "oem device-info") {
                return RiskLevel::SafeRead;
            }
            return RiskLevel::ModerateRepair;
        }

        if (toolName == "send_serial_at_command") {
            if (cmd == "at" || cmd == "ati" || cmd.contains("?") ||
                cmd.startsWith("at+devconinfo") || cmd.startsWith("at+cgm")) {
                return RiskLevel::SafeRead;
            }
            return RiskLevel::ModerateRepair;
        }

        return RiskLevel::ModerateRepair;
    }

    // --- تعريف الأدوات السبع الممنوحة للوكيل ---
    QJsonArray buildGeminiToolsSchema() const {
        auto makeProp = [](const QString &type, const QString &desc) {
            QJsonObject o;
            o["type"] = type;
            o["description"] = desc;
            return o;
        };

        QJsonArray decls;

        // 1. المسح الشامل لكل الأوضاع
        {
            QJsonObject fn;
            fn["name"] = "scan_device_interfaces";
            fn["description"] = "Scans all active connections: ADB, Fastboot, MTP (WPD), Modem COM USB ports, Qualcomm EDL 9008, MediaTek BROM/Preloader, Unisoc SPD, and driver error codes.";
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = QJsonObject();
            fn["parameters"] = params;
            decls.append(fn);
        }

        // 2. أداة فحص وضع MTP (WPD) وتحديد الموديل والتخزين ومنفذ COM المرافق
        {
            QJsonObject fn;
            fn["name"] = "inspect_mtp_device";
            fn["description"] = "Inspects connected MTP/WPD mobile devices in detail: Manufacturer, Model, VID/PID, Serial Number, internal storage accessibility (locked vs unlocked screen), and any paired USB Modem COM port exposed alongside MTP.";
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = QJsonObject();
            fn["parameters"] = params;
            decls.append(fn);
        }

        // 3. أداة فحص وتصنيف منافذ COM USB بذكاء (آمنة مع EDL/BROM وتقرأ AT للمودم)
        {
            QJsonObject fn;
            fn["name"] = "probe_com_port_info";
            fn["description"] = "Lists all USB COM/Modem ports, classifies chipset mode via VID/PID (Qualcomm EDL 9008, MTK BROM/Preloader, Unisoc SPD, Samsung/Vivo Modem), and safely reads AT device info (ATI, AT+DEVCONINFO, AT+CGMM) ONLY on text AT Modem ports (never disrupts binary BROM/EDL ports).";
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = QJsonObject();
            fn["parameters"] = params;
            decls.append(fn);
        }

        // 4. تنفيذ أوامر ADB
        {
            QJsonObject fn;
            fn["name"] = "run_adb_command";
            fn["description"] = "Executes an ADB command (without leading 'adb').";
            QJsonObject props;
            props["args"] = makeProp("STRING", "ADB arguments (e.g. 'shell getprop', 'shell logcat -d -b crash -t 80', 'shell pm clear pkg').");
            props["reason"] = makeProp("STRING", "Short Arabic explanation of why this command is needed.");
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = props;
            params["required"] = QJsonArray({"args", "reason"});
            fn["parameters"] = params;
            decls.append(fn);
        }

        // 5. تنفيذ أوامر Fastboot
        {
            QJsonObject fn;
            fn["name"] = "run_fastboot_command";
            fn["description"] = "Executes a Fastboot command (without leading 'fastboot').";
            QJsonObject props;
            props["args"] = makeProp("STRING", "Fastboot arguments (e.g. 'getvar all', 'set_active a', 'reboot').");
            props["reason"] = makeProp("STRING", "Short Arabic explanation.");
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = props;
            params["required"] = QJsonArray({"args", "reason"});
            fn["parameters"] = params;
            decls.append(fn);
        }

        // 6. إرسال أمر AT مخصص عبر منفذ COM USB
        {
            QJsonObject fn;
            fn["name"] = "send_serial_at_command";
            fn["description"] = "Sends a specific AT command to an active USB Modem/Diagnostic COM port (e.g. COM5). Do NOT use on EDL 9008 or MTK BROM binary ports.";
            QJsonObject props;
            props["com_port"] = makeProp("STRING", "COM port name like 'COM5'.");
            props["command"] = makeProp("STRING", "AT command string such as 'AT+DEVCONINFO' or 'AT+SWATD=0'.");
            props["reason"] = makeProp("STRING", "Short Arabic explanation.");
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = props;
            params["required"] = QJsonArray({"com_port", "command", "reason"});
            fn["parameters"] = params;
            decls.append(fn);
        }

        // 7. فحص وإصلاح تعريفات USB/MTP/COM
        {
            QJsonObject fn;
            fn["name"] = "manage_usb_driver";
            fn["description"] = "Lists devices with driver errors or restarts a hung USB/MTP/COM device instance using devcon or Windows PnP.";
            QJsonObject props;
            props["action"] = makeProp("STRING", "'list' or 'restart'.");
            props["hardware_id"] = makeProp("STRING", "Device Instance ID when action is 'restart'.");
            props["reason"] = makeProp("STRING", "Short Arabic explanation.");
            QJsonObject params;
            params["type"] = "OBJECT";
            params["properties"] = props;
            params["required"] = QJsonArray({"action", "reason"});
            fn["parameters"] = params;
            decls.append(fn);
        }

        QJsonObject toolWrapper;
        toolWrapper["function_declarations"] = decls;
        return QJsonArray({toolWrapper});
    }

    QString buildSystemPrompt() const {
        return
            "أنت مهندس صيانة وإصلاح هواتف أندرويد متقدم مدمج داخل أداة AbdullahTool Pro.\n"
            "لديك وصول مباشر لـ 7 أدوات فحص وإصلاح تغطي جميع أوضاع الاتصال: MTP (WPD)، COM USB (Modem / AT / EDL 9008 / MTK BROM / Preloader / Unisoc)، ADB، و Fastboot.\n"
            "قواعد العمل الصارمة:\n"
            "1. ابدأ دائماً بفحص الوضع الحقيقي للجهاز عبر `scan_device_interfaces`.\n"
            "2. إذا وجدت جهازاً في وضع **MTP** فاستدعِ فوراً `inspect_mtp_device` لمعرفة الموديل وحالة قفل الشاشة، وتحقق إن كان يفتح منفذ **COM Modem** مرافقاً لاستدعاء `probe_com_port_info` وقراءة بياناته الكاملة (مثل AT+DEVCONINFO).\n"
            "3. إذا وجدت منفذ **COM USB** فاستدعِ `probe_com_port_info` أولاً؛ وإياك أن ترسل أوامر AT لمنافذ EDL 9008 أو MTK BROM الثنائية.\n"
            "4. إذا كان العطل قابلاً للإصلاح بالأوامر (في ADB أو Fastboot أو Modem AT أو إعادة تشغيل تعريف معلق)، نفّذ خطوات الإصلاح المتدرجة ثم أعد الفحص للتأكد من نجاح الإصلاح.\n"
            "5. إذا كان الهاتف في وضع MTP نقي مقفل بدون COM أو ADB، وضّح بدقة ما تمت قراءته وحدود وضع MTP، واشرح للمستخدم الخطوة العملية للتبديل لوضع ADB أو Fastboot أو EDL/BROM.\n"
            "6. قدم تقريرك النهائي بالعربية بشكل منظم: [الوضع المكتشف]، [بيانات الجهاز]، [السبب الجذري]، [الإصلاح المنفذ أو الخطوة التالية].";
    }

    // --- إرسال طلب المستخدم مع حقن اللقطة الحية للمنافذ المشبوكة ---
    void startUserRequest(const QString &promptText) {
        QString key = apiKeyInput->text().trimmed();
        if (key.isEmpty()) {
            QMessageBox::warning(this, "مفتاح API مطلوب", "يرجى إدخال مفتاح Gemini API أولاً ثم الضغط على (حفظ).");
            return;
        }
        saveSettings();
        appendChat("أنت", promptText, "#6DD58C");

        QString enrichedPrompt = promptText;
        if (!m_lastLiveSnapshot.isEmpty()) {
            enrichedPrompt += "\n\n[لقطة المنافذ الحية المرصودة تلقائياً من نظام ويندوز الآن]:\n" + m_lastLiveSnapshot;
        }

        QJsonObject userMsg;
        userMsg["role"] = "user";
        QJsonObject txtPart;
        txtPart["text"] = enrichedPrompt;
        userMsg["parts"] = QJsonArray({txtPart});
        m_history.append(userMsg);

        m_loopStepCount = 0;
        setBusyState(true, "⏳ جاري التحليل والتواصل مع الوكيل...");
        sendNextGeminiRequest();
    }

    // --- التواصل مع Gemini API ---
    void sendNextGeminiRequest() {
        if (!m_isRunning) return;
        if (++m_loopStepCount > kMaxLoopSteps) {
            appendChat("النظام", "⚠️ تم الوصول للحد الأقصى لخطوات التنفيذ التلقائي في هذه الدورة (12 خطوة).", "#FCD34D");
            setBusyState(false, "● جاهز");
            return;
        }

        QString apiKey = apiKeyInput->text().trimmed();
        QString model = modelCombo->currentText().trimmed();
        if (model.isEmpty()) model = "gemini-2.5-flash";

        QString urlStr = QString("https://generativelanguage.googleapis.com/v1beta/models/%1:generateContent?key=%2")
                             .arg(model, apiKey);

        QJsonObject body;
        QJsonObject sysInst;
        QJsonObject sysPart;
        sysPart["text"] = buildSystemPrompt();
        sysInst["parts"] = QJsonArray({sysPart});
        body["system_instruction"] = sysInst;
        body["contents"] = m_history;
        body["tools"] = buildGeminiToolsSchema();

        QNetworkRequest req{QUrl(urlStr)};
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        req.setTransferTimeout(60000);

        setBusyState(true, QString("🧠 الوكيل يحلل ويفحص (خطوة %1)...").arg(m_loopStepCount));
        QNetworkReply *reply = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

        connect(reply, &QNetworkReply::finished, this, [=]() {
            QByteArray raw = reply->readAll();
            QNetworkReply::NetworkError netErr = reply->error();
            QString errStr = reply->errorString();
            reply->deleteLater();

            if (!m_isRunning) return;

            QJsonDocument doc = QJsonDocument::fromJson(raw);
            if (netErr != QNetworkReply::NoError && !doc.isObject()) {
                appendChat("خطأ اتصال", "تعذر الاتصال بخادم Gemini: " + errStr, "#F2B8B5");
                setBusyState(false, "✖ خطأ اتصال");
                return;
            }

            QJsonObject root = doc.object();
            if (root.contains("error")) {
                QString apiErr = root.value("error").toObject().value("message").toString();
                appendChat("خطأ API", apiErr.isEmpty() ? QString::fromUtf8(raw) : apiErr, "#F2B8B5");
                setBusyState(false, "✖ خطأ API");
                return;
            }

            QJsonArray candidates = root.value("candidates").toArray();
            if (candidates.isEmpty()) {
                appendChat("الوكيل", "لم يرد النموذج بنتيجة صالحة.", "#FCD34D");
                setBusyState(false, "● جاهز");
                return;
            }

            QJsonObject modelContent = candidates[0].toObject().value("content").toObject();
            m_history.append(modelContent);

            QJsonArray parts = modelContent.value("parts").toArray();
            m_pendingCalls.clear();
            m_collectedResponses = QJsonArray();

            for (const QJsonValue &pv : parts) {
                QJsonObject part = pv.toObject();
                if (part.contains("text")) {
                    QString txt = part.value("text").toString().trimmed();
                    if (!txt.isEmpty()) appendChat("مهندس الإصلاح AI", txt, "#A8C7FA");
                }
                if (part.contains("functionCall")) {
                    QJsonObject fc = part.value("functionCall").toObject();
                    PendingToolCall call;
                    call.name = fc.value("name").toString();
                    call.args = fc.value("args").toObject();
                    call.reason = call.args.value("reason").toString("فحص أو إصلاح الجهاز");
                    call.risk = classifyCommandRisk(call.name, call.args);
                    m_pendingCalls.append(call);
                }
            }

            if (m_pendingCalls.isEmpty()) {
                setBusyState(false, "✔ اكتملت المهمة");
            } else {
                processNextPendingToolCall();
            }
        });
    }

    // --- تنفيذ طابور الأدوات مع حاجز الأمان ---
    void processNextPendingToolCall() {
        if (!m_isRunning) return;

        if (m_pendingCalls.isEmpty()) {
            QJsonObject toolReplyMsg;
            toolReplyMsg["role"] = "user";
            toolReplyMsg["parts"] = m_collectedResponses;
            m_history.append(toolReplyMsg);
            sendNextGeminiRequest();
            return;
        }

        PendingToolCall next = m_pendingCalls.first();
        bool smartAutoMode = (modeCombo->currentIndex() == 1);
        bool needsApproval = (next.risk == RiskLevel::CriticalDestructive) ||
                             (next.risk == RiskLevel::ModerateRepair && !smartAutoMode);

        if (needsApproval) {
            m_waitingApproval = true;
            bool isCritical = (next.risk == RiskLevel::CriticalDestructive);
            approvalTitleLbl->setText(isCritical
                ? "🚨 تحذير: أمر حرج / يمسح بيانات أو يغيّر قسماً — يتطلب موافقتك:"
                : "🛠️ أمر إصلاح مقترح — يتطلب موافقتك للتنفيذ:");
            approvalCmdLbl->setText(formatToolCallForDisplay(next));
            approvalReasonLbl->setText("السبب: " + next.reason);
            approvalCard->setVisible(true);
            setBusyState(true, "⏸ بانتظار موافقتك...");
            return;
        }

        m_pendingCalls.removeFirst();
        executeAndRecordToolCall(next);
        processNextPendingToolCall();
    }

    void onUserApprovedTool() {
        if (!m_waitingApproval || m_pendingCalls.isEmpty()) return;
        m_waitingApproval = false;
        approvalCard->setVisible(false);

        PendingToolCall call = m_pendingCalls.takeFirst();
        appendChat("موافقة المستخدم", "✅ تم السماح بتنفيذ: " + formatToolCallForDisplay(call), "#6DD58C");
        executeAndRecordToolCall(call);
        processNextPendingToolCall();
    }

    void onUserRejectedTool() {
        if (!m_waitingApproval || m_pendingCalls.isEmpty()) return;
        m_waitingApproval = false;
        approvalCard->setVisible(false);

        PendingToolCall call = m_pendingCalls.takeFirst();
        appendChat("رفض المستخدم", "❌ تم رفض تنفيذ: " + formatToolCallForDisplay(call), "#F2B8B5");

        QJsonObject respObj;
        respObj["status"] = "rejected_by_user";
        respObj["message"] = "User rejected this action. Propose a safer alternative.";

        QJsonObject fnResp;
        fnResp["name"] = call.name;
        fnResp["response"] = respObj;

        QJsonObject part;
        part["functionResponse"] = fnResp;
        m_collectedResponses.append(part);

        processNextPendingToolCall();
    }

    QString formatToolCallForDisplay(const PendingToolCall &c) const {
        if (c.name == "scan_device_interfaces") return "scan_device_interfaces() [ADB + Fastboot + MTP + COM]";
        if (c.name == "inspect_mtp_device") return "inspect_mtp_device() [فحص MTP/WPD والتخزين]";
        if (c.name == "probe_com_port_info") return "probe_com_port_info() [فحص وتصنيف منافذ COM USB]";
        if (c.name == "run_adb_command") return "adb " + c.args.value("args").toString();
        if (c.name == "run_fastboot_command") return "fastboot " + c.args.value("args").toString();
        if (c.name == "send_serial_at_command") return QString("[%1] %2").arg(c.args.value("com_port").toString(), c.args.value("command").toString());
        if (c.name == "manage_usb_driver") return QString("driver %1 %2").arg(c.args.value("action").toString(), c.args.value("hardware_id").toString());
        return c.name;
    }

    void executeAndRecordToolCall(const PendingToolCall &call) {
        QString displayCmd = formatToolCallForDisplay(call);
        setBusyState(true, "⚙️ جاري التنفيذ: " + call.name);
        appendChat("تنفيذ تلقائي ⚙️", displayCmd + "\n(" + call.reason + ")", "#FCD34D");
        logToMain("تنفيذ: " + displayCmd, "INFO");

        QString output;
        if (call.name == "scan_device_interfaces") {
            output = execScanAllInterfaces();
        } else if (call.name == "inspect_mtp_device") {
            output = execInspectMtpDevices();
        } else if (call.name == "probe_com_port_info") {
            output = execProbeComUsbPorts();
        } else if (call.name == "run_adb_command") {
            output = execProcessSync(m_adbPath, QProcess::splitCommand(call.args.value("args").toString()), 20000);
        } else if (call.name == "run_fastboot_command") {
            output = execProcessSync(getFastbootPath(), QProcess::splitCommand(call.args.value("args").toString()), 20000);
        } else if (call.name == "send_serial_at_command") {
            output = execSerialAtCommand(call.args.value("com_port").toString(), call.args.value("command").toString());
        } else if (call.name == "manage_usb_driver") {
            output = execDriverUtility(call.args.value("action").toString(), call.args.value("hardware_id").toString());
        } else {
            output = "ERROR: Unknown tool: " + call.name;
        }

        if (output.size() > 12000) {
            output = output.left(6000) + "\n... [تم اختصار الوسط] ...\n" + output.right(5500);
        }

        logToMain("نتيجة " + call.name + ": " + output.left(300), "OUTPUT");

        QJsonObject respObj;
        respObj["result"] = output;

        QJsonObject fnResp;
        fnResp["name"] = call.name;
        fnResp["response"] = respObj;

        QJsonObject part;
        part["functionResponse"] = fnResp;
        m_collectedResponses.append(part);
    }

    QString execProcessSync(const QString &program, const QStringList &args, int timeoutMs = 15000) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(program, args);
        if (!p.waitForStarted(3000)) return "ERROR: Failed to start " + program;
        if (!p.waitForFinished(timeoutMs)) {
            p.kill();
            return "ERROR: Timed out after " + QString::number(timeoutMs / 1000) + "s.\n" + QString::fromUtf8(p.readAll());
        }
        QString out = QString::fromUtf8(p.readAll()).trimmed();
        return out.isEmpty() ? QString("(ExitCode=%1, no output)").arg(p.exitCode()) : out;
    }

    // --- 1. المسح الشامل ---
    QString execScanAllInterfaces() {
        QString report;
        report += "=== 1. ADB DEVICES ===\n" + execProcessSync(m_adbPath, {"devices", "-l"}, 5000) + "\n\n";
        report += "=== 2. FASTBOOT DEVICES ===\n" + execProcessSync(getFastbootPath(), {"devices"}, 5000) + "\n\n";
        report += "=== 3. MTP (WPD) + COM USB + BROM / EDL / MODEM ===\n";
        QString psScript = R"(
Get-CimInstance Win32_PnPEntity | Where-Object {
    ($_.PNPClass -in @('Ports','Modem','WPD','AndroidUsbDeviceClass','USBDevice') -or
     $_.Name -match 'COM\d+|MTP|ADB|Fastboot|Qualcomm|9008|MediaTek|MTK|PreLoader|BROM|Samsung|Vivo|Xiaomi|Android|Spreadtrum|Unisoc' -or
     $_.ConfigManagerErrorCode -ne 0) -and ($_.DeviceID -notmatch 'ACPI\\PNP0501')
} | Select-Object PNPClass, Name, Manufacturer, Status, ConfigManagerErrorCode, DeviceID | Format-List | Out-String -Width 200
)";
        report += execProcessSync("powershell", {"-NoProfile", "-Command", psScript}, 10000);
        return report;
    }

    // --- 2. فحص وضع MTP (WPD) بالتفصيل + التحقق من إمكانية الوصول للتخزين ومنفذ COM المرافق ---
    QString execInspectMtpDevices() {
        QString psScript = R"(
Write-Output '--- [WPD / MTP DEVICES] ---'
$wpd = Get-CimInstance Win32_PnPEntity | Where-Object { $_.PNPClass -eq 'WPD' -or $_.Name -match 'MTP' }
if (-not $wpd) {
    Write-Output 'NO_MTP_DEVICE_FOUND'
} else {
    foreach ($d in $wpd) {
        Write-Output "Name: $($d.Name)"
        Write-Output "Manufacturer: $($d.Manufacturer)"
        Write-Output "Status: $($d.Status) | ErrorCode: $($d.ConfigManagerErrorCode)"
        Write-Output "DeviceID: $($d.DeviceID)"
        if ($d.DeviceID -match 'VID_([0-9A-F]{4})&PID_([0-9A-F]{4})') {
            Write-Output "USB_ID: VID=$($Matches[1]) PID=$($Matches[2])"
        }
        Write-Output '---'
    }
}

Write-Output '--- [MTP STORAGE ACCESSIBILITY CHECK] ---'
try {
    $shell = New-Object -ComObject Shell.Application
    $myPC = $shell.Namespace(17)
    foreach ($item in $myPC.Items()) {
        if ($item.Path -like '*::{20D04FE0-3AEA-1069-A2D8-08002B30309D}*' -or $item.Type -match 'Mobile|Phone|Portable|هاتف|محمول') {
            $subCount = 0
            try { $subCount = $item.GetFolder.Items().Count } catch {}
            $lockState = if ($subCount -gt 0) { "UNLOCKED_ACCESSIBLE ($subCount storage roots)" } else { "LOCKED_OR_NO_FILE_TRANSFER_PERMISSION" }
            Write-Output "ShellDevice: $($item.Name) | State: $lockState"
        }
    }
} catch {
    Write-Output "ShellQueryError: $($_.Exception.Message)"
}

Write-Output '--- [PAIRED USB MODEM / COM PORTS] ---'
$coms = Get-CimInstance Win32_PnPEntity | Where-Object { ($_.PNPClass -in @('Ports','Modem')) -and ($_.DeviceID -notmatch 'ACPI\\PNP0501') }
if ($coms) {
    $coms | Select-Object Name, DeviceID, Status | Format-List | Out-String -Width 180
} else {
    Write-Output 'NO_PAIRED_COM_PORT'
}
)";
        return execProcessSync("powershell", {"-NoProfile", "-Command", psScript}, 10000);
    }

    // --- 3. فحص وتصنيف منافذ COM USB وقراءة معلومات AT الآمنة لمنافذ المودم فقط ---
    QString execProbeComUsbPorts() {
        QString psScript = R"(
$ports = Get-CimInstance Win32_PnPEntity | Where-Object {
    ($_.PNPClass -in @('Ports','Modem') -or $_.Name -match '\(COM\d+\)') -and ($_.DeviceID -notmatch 'ACPI\\PNP0501')
}
foreach ($p in $ports) {
    Write-Output "$($p.Name)|$($p.DeviceID)|$($p.Status)|ERR=$($p.ConfigManagerErrorCode)"
}
)";
        QString raw = execProcessSync("powershell", {"-NoProfile", "-Command", psScript}, 8000);
        if (raw.isEmpty() || raw.startsWith("(ExitCode=")) {
            return "NO_USB_COM_PORTS_DETECTED";
        }

        QString report;
        QRegularExpression comRx("\\((COM\\d+)\\)", QRegularExpression::CaseInsensitiveOption);

        for (const QString &line : raw.split('\n', Qt::SkipEmptyParts)) {
            QStringList cols = line.trimmed().split('|');
            QString name = cols.value(0);
            QString devId = cols.value(1);
            QString status = cols.value(2);
            QString errCode = cols.value(3);

            QString upper = (name + " " + devId).toUpper();
            QString modeClass = "Generic USB Serial / Modem";
            bool isBinaryDownloadPort = false;

            if (upper.contains("VID_05C6&PID_9008") || upper.contains("9008")) {
                modeClass = "Qualcomm HS-USB QDLoader 9008 (EDL Binary Mode)";
                isBinaryDownloadPort = true;
            } else if (upper.contains("VID_0E8D&PID_0003") || upper.contains("BROM")) {
                modeClass = "MediaTek USB Port (BROM Binary Mode)";
                isBinaryDownloadPort = true;
            } else if (upper.contains("VID_0E8D&PID_2000") || upper.contains("PRELOADER")) {
                modeClass = "MediaTek PreLoader USB VCOM (Binary Mode)";
                isBinaryDownloadPort = true;
            } else if (upper.contains("VID_1782") || upper.contains("UNISOC") || upper.contains("SPREADTRUM")) {
                modeClass = "Unisoc / Spreadtrum Diagnostics/Download Port";
                isBinaryDownloadPort = true;
            } else if (upper.contains("VID_04E8") || upper.contains("SAMSUNG")) {
                modeClass = "Samsung Mobile USB Modem (AT Supported)";
            } else if (upper.contains("VID_2D95") || upper.contains("VIVO")) {
                modeClass = "Vivo USB Modem / Diagnostic Port";
            }

            report += QString("Port: %1\n  Mode: %2\n  DeviceID: %3\n  Status: %4 (%5)\n")
                          .arg(name, modeClass, devId, status, errCode);

            QRegularExpressionMatch m = comRx.match(name);
            if (m.hasMatch()) {
                QString comName = m.captured(1).toUpper();
                if (isBinaryDownloadPort) {
                    report += "  AT_Probe: [Skipped safely - Binary Flash/EDL/BROM port]\n";
                } else if (errCode == "ERR=0") {
                    QString ati = execSerialAtCommand(comName, "ATI");
                    QString devInfo = execSerialAtCommand(comName, "AT+DEVCONINFO");
                    report += "  AT_ATI: " + ati.replace('\n', ' ') + "\n";
                    if (!devInfo.contains("ERROR") && !devInfo.contains("No response")) {
                        report += "  AT_DEVCONINFO: " + devInfo.replace('\n', ' ') + "\n";
                    }
                }
            }
            report += "---\n";
        }
        return report;
    }

    // --- 4. إرسال أمر AT مباشر عبر Win32 Serial API ---
    QString execSerialAtCommand(const QString &comPortRaw, const QString &atCmd) {
        QString port = comPortRaw.trimmed().toUpper();
        if (!port.startsWith("COM")) return "ERROR: Invalid COM port format.";
        std::wstring winPath = L"\\\\.\\" + port.toStdWString();

        HANDLE hSerial = CreateFileW(winPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hSerial == INVALID_HANDLE_VALUE) {
            return QString("ERROR: Cannot open %1 (Win32 Error %2).").arg(port).arg(GetLastError());
        }

        DCB dcb{};
        dcb.DCBlength = sizeof(dcb);
        if (GetCommState(hSerial, &dcb)) {
            dcb.BaudRate = CBR_115200;
            dcb.ByteSize = 8;
            dcb.StopBits = ONESTOPBIT;
            dcb.Parity = NOPARITY;
            dcb.fDtrControl = DTR_CONTROL_ENABLE;
            dcb.fRtsControl = RTS_CONTROL_ENABLE;
            SetCommState(hSerial, &dcb);
        }

        COMMTIMEOUTS timeouts{};
        timeouts.ReadIntervalTimeout = 120;
        timeouts.ReadTotalTimeoutConstant = 1500;
        timeouts.ReadTotalTimeoutMultiplier = 10;
        timeouts.WriteTotalTimeoutConstant = 1000;
        SetCommTimeouts(hSerial, &timeouts);

        PurgeComm(hSerial, PURGE_RXCLEAR | PURGE_TXCLEAR);

        QByteArray payload = (atCmd.trimmed() + "\r\n").toUtf8();
        DWORD written = 0;
        WriteFile(hSerial, payload.constData(), static_cast<DWORD>(payload.size()), &written, nullptr);

        QByteArray response;
        char buf[1024];
        DWORD bytesRead = 0;
        while (ReadFile(hSerial, buf, sizeof(buf) - 1, &bytesRead, nullptr) && bytesRead > 0) {
            response.append(buf, static_cast<int>(bytesRead));
            if (response.contains("OK") || response.contains("ERROR")) break;
        }

        CloseHandle(hSerial);
        QString replyStr = QString::fromUtf8(response).trimmed();
        return replyStr.isEmpty() ? "(No response from " + port + ")" : replyStr;
    }

    // --- 5. إدارة وإعادة تشغيل تعريفات USB/MTP/COM ---
    QString execDriverUtility(const QString &action, const QString &hwId) {
        QString devcon = getDevconPath();
        if (action.toLower() == "list") {
            if (!devcon.isEmpty()) return execProcessSync(devcon, {"status", "*"}, 8000);
            return execProcessSync("powershell", {"-NoProfile", "-Command",
                "Get-CimInstance Win32_PnPEntity | Where-Object { $_.ConfigManagerErrorCode -ne 0 } | Select-Object Name, ConfigManagerErrorCode, DeviceID | Format-List"}, 8000);
        }
        if (action.toLower() == "restart" && !hwId.isEmpty()) {
            if (!devcon.isEmpty()) return execProcessSync(devcon, {"restart", hwId}, 10000);
            QString safeId = hwId;
            safeId.replace("'", "''");
            return execProcessSync("powershell", {"-NoProfile", "-Command",
                QString("Disable-PnpDevice -InstanceId '%1' -Confirm:$false; Start-Sleep -Seconds 1; Enable-PnpDevice -InstanceId '%1' -Confirm:$false").arg(safeId)}, 12000);
        }
        return "ERROR: Invalid driver utility arguments.";
    }
};
