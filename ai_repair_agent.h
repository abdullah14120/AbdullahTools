#pragma once

#include "runtime_manager.h"
#include "plugin_manager_page.h"

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QTextEdit>
#include <QTextCursor>
#include <QCheckBox>
#include <QMessageBox>
#include <QSettings>
#include <QProcess>
#include <QTimer>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QBuffer>
#include <QDesktopServices>
#include <QCoreApplication>
#include <QAbstractNativeEventFilter>
#include <QDateTime>
#include <QRegularExpression>
#include <QUrl>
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

// مراقب أحداث توصيل وفصل أجهزة USB/COM/MTP الفوري في ويندوز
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
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    enum class RiskLevel {
        SafeRead,           // مستوى 1: فحص وقراءة فقط
        ModerateRepair,     // مستوى 2: إصلاح آمن قابل للتراجع
        CriticalDestructive // مستوى 3: مسح أو تفليش أو تغيير جذري
    };

    struct PendingToolCall {
        QString callId;     // مطلوب لمزودات OpenAI-Compatible
        QString name;
        QJsonObject args;
        QString reason;
        RiskLevel risk;
    };

    AiRepairAgentPage(const QString &adbExePath, LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_adbPath(adbExePath), m_logger(std::move(logger)) {
        m_net = new QNetworkAccessManager(this);
        LabRuntimeManager::instance().ensureWorkspaces();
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
    QComboBox *providerCombo = nullptr;
    QLineEdit *baseUrlInput = nullptr;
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
    QJsonArray m_geminiHistory;
    QJsonArray m_openaiHistory;
    QList<PendingToolCall> m_pendingCalls;
    QJsonArray m_collectedGeminiParts;
    QJsonArray m_collectedOpenAiToolMsgs;
    QByteArray m_pendingVisionJpeg; // صورة شاشة الهاتف الملتقطة لإرفاقها في الدورة التالية
    bool m_isRunning = false;
    bool m_waitingApproval = false;
    int m_loopStepCount = 0;
    const int kMaxLoopSteps = 16;

    bool isGeminiProvider() const {
        return providerCombo->currentIndex() == 0;
    }

    QString activeAdbPath() const {
        QString rmAdb = LabRuntimeManager::instance().adbExe();
        return QFile::exists(rmAdb) ? rmAdb : m_adbPath;
    }

    void logToMain(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[AI-Orchestrator] " + msg, level);
    }

    // --- بناء الواجهة ---
    void buildUi() {
        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);

        QFrame *card = new QFrame(this);
        card->setObjectName("Card");
        QVBoxLayout *layout = new QVBoxLayout(card);
        layout->setContentsMargins(18, 12, 18, 12);
        layout->setSpacing(8);

        // 1. الشريط العلوي
        QHBoxLayout *headerRow = new QHBoxLayout();
        QLabel *title = new QLabel("🤖 العقل المدبّر للصيانة الذاتية (13 أداة + Vision + MTK/EDL + UAD + Playbooks)", card);
        title->setStyleSheet("font-size: 15px; font-weight: bold; color: #E3E3E3;");

        agentStatusBadge = new QLabel("● جاهز للفحص والإصلاح", card);
        agentStatusBadge->setStyleSheet("background-color: #131314; color: #6DD58C; border: 1px solid #282A2C; border-radius: 12px; padding: 5px 12px; font-size: 12px; font-weight: bold;");

        headerRow->addWidget(title);
        headerRow->addStretch();
        headerRow->addWidget(agentStatusBadge);
        layout->addLayout(headerRow);

        // 2. شريط الرصد الفوري
        QHBoxLayout *liveRow = new QHBoxLayout();
        livePortBanner = new QLabel("🔌 بانتظار شبك الهاتف عبر USB (MTP / COM / ADB / Fastboot / MTK BROM / Qualcomm EDL 9008)...", card);
        livePortBanner->setStyleSheet("background-color: #131314; color: #A8C7FA; border: 1px solid #282A2C; border-radius: 8px; padding: 6px 12px; font-size: 12px; font-weight: bold;");

        chkAutoDiagnoseOnPlug = new QCheckBox("⚡ تشخيص تلقائي فور شبك الهاتف", card);
        chkAutoDiagnoseOnPlug->setStyleSheet("color: #FCD34D; font-weight: bold; font-size: 12px;");

        liveRow->addWidget(livePortBanner, 1);
        liveRow->addWidget(chkAutoDiagnoseOnPlug);
        layout->addLayout(liveRow);

        // 3. إعدادات المزود (Gemini أو OpenAI/DeepSeek/Ollama)
        QHBoxLayout *cfgRow1 = new QHBoxLayout();
        providerCombo = new QComboBox(card);
        providerCombo->addItems({
            "Gemini API (مباشر + Vision)",
            "OpenAI-Compatible (DeepSeek / OpenRouter / Ollama)"
        });
        providerCombo->setFixedWidth(250);
        connect(providerCombo, &QComboBox::currentIndexChanged, this, [this]() { onProviderChanged(); });

        baseUrlInput = new QLineEdit(card);
        baseUrlInput->setPlaceholderText("Base URL (مثال: http://localhost:11434/v1/chat/completions أو https://api.deepseek.com/chat/completions)");

        apiKeyInput = new QLineEdit(card);
        apiKeyInput->setEchoMode(QLineEdit::Password);
        apiKeyInput->setPlaceholderText("مفتاح API (اتركه فارغاً لـ Ollama المحلي)...");

        cfgRow1->addWidget(providerCombo);
        cfgRow1->addWidget(baseUrlInput, 2);
        cfgRow1->addWidget(apiKeyInput, 2);
        layout->addLayout(cfgRow1);

        QHBoxLayout *cfgRow2 = new QHBoxLayout();
        modelCombo = new QComboBox(card);
        modelCombo->setEditable(true);
        modelCombo->addItems({"gemini-4-hydrogen", "gemini-2.5-pro", "deepseek-chat", "qwen2.5:14b", "gpt-4o-mini"});
        modelCombo->setFixedWidth(185);

        modeCombo = new QComboBox(card);
        modeCombo->addItems({
            "🛡️ إشراف كامل (موافقة قبل كل إصلاح)",
            "⚡ إصلاح ذكي تلقائي (تأكيد للحرج فقط)"
        });
        modeCombo->setCurrentIndex(1);
        modeCombo->setFixedWidth(235);

        QPushButton *saveCfgBtn = new QPushButton("💾 حفظ", card);
        saveCfgBtn->setProperty("class", "SecondaryBtn");
        connect(saveCfgBtn, &QPushButton::clicked, this, [this]() {
            saveSettings();
            appendChat("النظام", "✔ تم حفظ إعدادات الوكيل بنجاح.", "#6DD58C");
        });

        QPushButton *exportReportBtn = new QPushButton("📄 تصدير تقرير HTML", card);
        exportReportBtn->setProperty("class", "SecondaryBtn");
        connect(exportReportBtn, &QPushButton::clicked, this, [this]() { exportSessionReportHtml(); });

        QPushButton *resetChatBtn = new QPushButton("🧹 جلسة جديدة", card);
        resetChatBtn->setProperty("class", "SecondaryBtn");
        connect(resetChatBtn, &QPushButton::clicked, this, [this]() {
            stopAgentLoop();
            m_geminiHistory = QJsonArray();
            m_openaiHistory = QJsonArray();
            chatView->clear();
            appendChat("الوكيل", "جلسة جديدة جاهزة! كافة محركات المختبر (MTK / EDL / UAD / Payload / ABE / Vision / Playbooks) متصلة وتحت أمرك.", "#A8C7FA");
        });

        cfgRow2->addWidget(new QLabel("النموذج:", card));
        cfgRow2->addWidget(modelCombo);
        cfgRow2->addWidget(modeCombo);
        cfgRow2->addStretch();
        cfgRow2->addWidget(saveCfgBtn);
        cfgRow2->addWidget(exportReportBtn);
        cfgRow2->addWidget(resetChatBtn);
        layout->addLayout(cfgRow2);

        // 4. نافذة المحادثة
        chatView = new QTextEdit(card);
        chatView->setReadOnly(true);
        chatView->document()->setDocumentMargin(12);
        chatView->setStyleSheet(R"CSS(
            QTextEdit {
                background-color: #131314;
                color: #E3E3E3;
                border: 1px solid #282A2C;
                border-radius: 12px;
                font-family: 'IBM Plex Sans Arabic', 'Segoe UI', sans-serif;
                font-size: 13px;
                padding: 0px;
            }
        )CSS");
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
        connect(approveBtn, &QPushButton::clicked, this, [this]() { onUserApprovedTool(); });

        QPushButton *rejectBtn = new QPushButton("❌ رفض وطلب بديل آمن", approvalCard);
        rejectBtn->setProperty("class", "DangerBtn");
        connect(rejectBtn, &QPushButton::clicked, this, [this]() { onUserRejectedTool(); });

        appBtns->addWidget(approveBtn);
        appBtns->addWidget(rejectBtn);
        appBtns->addStretch();

        appLayout->addWidget(approvalTitleLbl);
        appLayout->addWidget(approvalCmdLbl);
        appLayout->addWidget(approvalReasonLbl);
        appLayout->addLayout(appBtns);
        layout->addWidget(approvalCard);

        // 6. أزرار الاختصارات الاحترافية
        QHBoxLayout *quickRow = new QHBoxLayout();
        autoScanFixBtn = new QPushButton("📡 مسح وتشخيص شامل", card);
        autoScanFixBtn->setProperty("class", "SecondaryBtn");
        connect(autoScanFixBtn, &QPushButton::clicked, this, [this]() {
            startUserRequest("قم بمسح جميع واجهات ومنافذ الهاتف المتصل حالياً (MTP / COM / ADB / Fastboot / MTK BROM / Qualcomm EDL 9008)، حدد حالته الكاملة والمحرك الأنسب له، وأعطني تقريراً وخطة إصلاح.");
        });

        QPushButton *visionBtn = new QPushButton("👁️ رؤية الشاشة والتحليل (Vision)", card);
        visionBtn->setProperty("class", "SecondaryBtn");
        connect(visionBtn, &QPushButton::clicked, this, [this]() {
            startUserRequest("استخدم أداة capture_screen_and_ui لالتقاط صورة حية لشاشة الهاتف وقراءة شجرة عناصرها، ثم أخبرني ماذا يظهر على الشاشة بالضبط وما هي الخطوة التالية لحل المشكلة.");
        });

        QPushButton *uadAuditBtn = new QPushButton("🛡️ تدقيق حزم النظام (UAD)", card);
        uadAuditBtn->setProperty("class", "SecondaryBtn");
        connect(uadAuditBtn, &QPushButton::clicked, this, [this]() {
            startUserRequest("افحص الحزم المثبتة على الهاتف وقارنها بقاعدة UAD (uad_lookup_and_manage)، وحدد الحزم المستهلكة أو الدعائية الآمنة للإزالة (Recommended) مع الحذر التام من حزم Unsafe.");
        });

        QPushButton *chipsetBtn = new QPushButton("🔬 فحص BROM / EDL واللودر", card);
        chipsetBtn->setProperty("class", "SecondaryBtn");
        connect(chipsetBtn, &QPushButton::clicked, this, [this]() {
            startUserRequest("افحص منافذ BROM و EDL 9008 المتصلة، وإذا كان الجهاز MediaTek اقرأ جدول الأقسام عبر run_mtk_engine، وإذا كان Qualcomm طابق اللودر المناسب تلقائياً عبر match_and_run_edl.");
        });

        stopLoopBtn = new QPushButton("⏹ إيقاف", card);
        stopLoopBtn->setProperty("class", "DangerBtn");
        stopLoopBtn->setEnabled(false);
        connect(stopLoopBtn, &QPushButton::clicked, this, [this]() { stopAgentLoop(); });

        quickRow->addWidget(autoScanFixBtn);
        quickRow->addWidget(visionBtn);
        quickRow->addWidget(uadAuditBtn);
        quickRow->addWidget(chipsetBtn);
        quickRow->addStretch();
        quickRow->addWidget(stopLoopBtn);
        layout->addLayout(quickRow);

        // 7. سطر الإدخال
        QHBoxLayout *inputRow = new QHBoxLayout();
        userPromptInput = new QLineEdit(card);
        userPromptInput->setPlaceholderText("اشرح المشكلة أو اطلب من الوكيل تشغيل أي محرك (مثال: افحص الشاشة، أو طابق لودر Vivo، أو نظّف الحزم)...");

        sendBtn = new QPushButton("🚀 إرسال وتنفيذ", card);
        sendBtn->setProperty("class", "ActionBtn");

        auto sendAction = [this]() {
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
        appendChat("الوكيل", "مرحباً في النسخة الشخصية المتكاملة! أمتلك الآن 13 أداة متصلة مباشرة بكل محركات المختبر: الرؤية الحية للشاشة (Vision)، محرك MTKClient، مطابقة لودرات Qualcomm EDL، قاعدة UAD، مستخرج Payload، فك تشفير ABE، وذاكرة Playbooks الخاصة بك.", "#A8C7FA");
    }

    void onProviderChanged() {
        bool gemini = isGeminiProvider();
        baseUrlInput->setEnabled(!gemini);
        if (gemini) {
            baseUrlInput->setPlaceholderText("يتم الاتصال تلقائياً بخادم Google Gemini الرسمي");
        } else {
            if (baseUrlInput->text().trimmed().isEmpty()) {
                baseUrlInput->setText("http://localhost:11434/v1/chat/completions");
            }
            baseUrlInput->setPlaceholderText("مثال: https://api.deepseek.com/chat/completions أو http://localhost:11434/v1/chat/completions");
        }
    }

    // --- مراقب توصيل USB الفوري ---
    void setupUsbHotPlugDetection() {
        m_plugDebounceTimer = new QTimer(this);
        m_plugDebounceTimer->setSingleShot(true);
        m_plugDebounceTimer->setInterval(1500);
        connect(m_plugDebounceTimer, &QTimer::timeout, this, [this]() { runAsyncHotPlugScan(); });

        m_usbWatcher = new UsbHotPlugWatcher([this]() {
            QMetaObject::invokeMethod(this, [this]() {
                m_plugDebounceTimer->start();
            }, Qt::QueuedConnection);
        });

        if (QCoreApplication::instance()) {
            QCoreApplication::instance()->installNativeEventFilter(m_usbWatcher);
        }
        QTimer::singleShot(1200, this, [this]() { runAsyncHotPlugScan(); });
    }

    void runAsyncHotPlugScan() {
        if (m_bgScanRunning) return;
        m_bgScanRunning = true;

        QString psScript = R"PS(
$items = Get-CimInstance Win32_PnPEntity | Where-Object {
    $_.PNPClass -in @('Ports','Modem','WPD','AndroidUsbDeviceClass','USBDevice') -or
    $_.Name -match 'COM\d+|MTP|ADB|Fastboot|Qualcomm|9008|MediaTek|MTK|PreLoader|BROM|Samsung|Vivo|Xiaomi|Android|Spreadtrum|Unisoc'
}
foreach ($d in $items) {
    $cls = if ($d.PNPClass) { $d.PNPClass } else { 'USB' }
    Write-Output "$cls|$($d.Name)|$($d.DeviceID)|ERR=$($d.ConfigManagerErrorCode)"
}
)PS";
        QProcess *proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this, proc](int, QProcess::ExitStatus) {
            m_bgScanRunning = false;
            QString raw = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
            proc->deleteLater();

            QStringList detectedTags, phoneLines;
            for (const QString &line : raw.split('\n', Qt::SkipEmptyParts)) {
                QString l = line.trimmed();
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
            bool isNewPlug = (!newSig.isEmpty() && newSig != m_lastDetectedSignature);
            m_lastDetectedSignature = newSig;
            m_lastLiveSnapshot = phoneLines.join("\n");

            if (phoneLines.isEmpty()) {
                livePortBanner->setText("🔌 لا يوجد هاتف متصل حالياً عبر USB — اشبك الهاتف بأي وضع للرصد التلقائي.");
                livePortBanner->setStyleSheet("background-color: #131314; color: #8E918F; border: 1px solid #282A2C; border-radius: 8px; padding: 6px 12px; font-size: 12px;");
                return;
            }

            QString modesSummary = detectedTags.isEmpty() ? "جهاز USB" : detectedTags.join(" + ");
            livePortBanner->setText("🟢 متصل الآن [" + modesSummary + "] (" + QString::number(phoneLines.size()) + " واجهة نشطة)");
            livePortBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border: 1px solid #28A745; border-radius: 8px; padding: 6px 12px; font-size: 12px; font-weight: bold;");

            if (isNewPlug) {
                logToMain("تم رصد توصيل هاتف جديد: [" + modesSummary + "]", "SUCCESS");
                if (chkAutoDiagnoseOnPlug->isChecked() && !m_isRunning && (!apiKeyInput->text().trimmed().isEmpty() || !isGeminiProvider())) {
                    appendChat("رادار USB الفوري ⚡", "تم رصد هاتف جديد في وضع: [" + modesSummary + "]. جاري بدء الفحص التلقائي...", "#6DD58C");
                    startUserRequest("تم للتو شبك هاتف جديد في وضع (" + modesSummary + "). افحصه فوراً بالأدوات المناسبة لوضعه واعرض حالته الفنية وهل يوجد به أي خلل.");
                }
            }
        });
        proc->start("powershell", {"-NoProfile", "-Command", psScript});
    }

    void loadSettings() {
        QSettings s("AbdullahTool", "ProAI");
        providerCombo->setCurrentIndex(s.value("provider_idx", 0).toInt());
        baseUrlInput->setText(s.value("openai_base_url", "http://localhost:11434/v1/chat/completions").toString());
        apiKeyInput->setText(s.value("gemini_api_key", "").toString());

        QString savedModel = s.value("gemini_model", "gemini-4-hydrogen").toString().trimmed();
        if (savedModel.isEmpty() || savedModel == "gemini-2.5-flash") savedModel = "gemini-4-hydrogen";
        modelCombo->setCurrentText(savedModel);

        modeCombo->setCurrentIndex(s.value("repair_mode", 1).toInt());
        chkAutoDiagnoseOnPlug->setChecked(s.value("auto_diagnose_on_plug", false).toBool());
        onProviderChanged();
    }

    void saveSettings() {
        QSettings s("AbdullahTool", "ProAI");
        s.setValue("provider_idx", providerCombo->currentIndex());
        s.setValue("openai_base_url", baseUrlInput->text().trimmed());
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

    void exportSessionReportHtml() {
        QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
        QString outPath = LabRuntimeManager::instance().workspacesDir() + "/Reports/RepairReport_" + ts + ".html";
        QFile f(outPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, "خطأ", "تعذر حفظ التقرير في: " + outPath);
            return;
        }
        QString html = QString(
            "<!DOCTYPE html><html lang='ar' dir='rtl'><head><meta charset='utf-8'>"
            "<title>تقرير صيانة AbdullahTool Lab - %1</title>"
            "<style>body{background:#131314;color:#E3E3E3;font-family:'Segoe UI',Tahoma,sans-serif;max-width:960px;margin:24px auto;padding:20px;}"
            "h1{color:#A8C7FA;border-bottom:1px solid #282A2C;padding-bottom:10px;}</style></head><body>"
            "<h1>تقرير الفحص والإصلاح الذكي — AbdullahTool Lab</h1><p>التاريخ: %1</p>%2</body></html>"
        ).arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"), chatView->toHtml());
        f.write(html.toUtf8());
        f.close();
        logToMain("✔ تم تصدير تقرير الصيانة إلى: " + outPath, "SUCCESS");
        QDesktopServices::openUrl(QUrl::fromLocalFile(outPath));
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
        m_collectedGeminiParts = QJsonArray();
        m_collectedOpenAiToolMsgs = QJsonArray();
        m_pendingVisionJpeg.clear();
        m_waitingApproval = false;
        approvalCard->setVisible(false);
        setBusyState(false, "● متوقف / جاهز");
    }

    // --- تصنيف الخطورة (حاجز الأمان الثلاثي في C++) ---
    RiskLevel classifyCommandRisk(const QString &toolName, const QJsonObject &args) const {
        if (toolName == "scan_device_interfaces" ||
            toolName == "inspect_mtp_device" ||
            toolName == "probe_com_port_info" ||
            toolName == "capture_screen_and_ui" ||
            toolName == "save_repair_playbook") {
            return RiskLevel::SafeRead;
        }

        if (toolName == "extract_payload_or_abe") return RiskLevel::SafeRead;

        if (toolName == "uad_lookup_and_manage") {
            QString act = args.value("action").toString().toLower();
            if (act == "lookup" || act == "audit_device") return RiskLevel::SafeRead;
            if (act == "uninstall") return RiskLevel::CriticalDestructive;
            return RiskLevel::ModerateRepair;
        }

        if (toolName == "run_mtk_engine") {
            QString a = args.value("args").toString().toLower().trimmed();
            if (a.startsWith("printgpt") || a.startsWith("r ") || a.startsWith("rf ") || a.startsWith("rl ")) {
                return RiskLevel::SafeRead;
            }
            return RiskLevel::CriticalDestructive;
        }

        if (toolName == "match_and_run_edl") {
            QString act = args.value("action").toString().toLower();
            QString a = args.value("edl_args").toString().toLower().trimmed();
            if (act == "match_only") return RiskLevel::SafeRead;
            if (a.startsWith("printgpt") || a.startsWith("r ") || a == "reset") return RiskLevel::SafeRead;
            return RiskLevel::CriticalDestructive;
        }

        if (toolName == "run_plugin") {
            LabPluginInfo pInfo;
            if (LabPluginRegistry::instance().findById(args.value("plugin_id").toString(), pInfo)) {
                if (pInfo.risk == "safe") return RiskLevel::SafeRead;
                if (pInfo.risk == "critical") return RiskLevel::CriticalDestructive;
            }
            return RiskLevel::ModerateRepair;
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
                "devices", "get-state", "get-serialno", "shell getprop", "shell dumpsys",
                "shell df", "shell ls", "shell cat /proc/", "shell pm list", "shell pm path",
                "shell logcat -d", "shell settings get", "shell settings list", "shell ip ",
                "shell uname", "shell whoami", "shell id"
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

    // --- تعريف الأدوات (صيغة موحدة تُحوّل لـ Gemini و OpenAI) ---
    QJsonArray buildUnifiedToolDeclarations(bool openAiLowerTypes) const {
        auto t = [openAiLowerTypes](const QString &upper) {
            return openAiLowerTypes ? upper.toLower() : upper;
        };
        auto prop = [&](const QString &type, const QString &desc) {
            QJsonObject o;
            o["type"] = t(type);
            o["description"] = desc;
            return o;
        };
        auto makeTool = [&](const QString &name, const QString &desc, const QJsonObject &props, const QStringList &req) {
            QJsonObject fn;
            fn["name"] = name;
            fn["description"] = desc;
            QJsonObject params;
            params["type"] = t("OBJECT");
            params["properties"] = props;
            if (!req.isEmpty()) {
                QJsonArray r;
                for (const QString &s : req) r.append(s);
                params["required"] = r;
            }
            fn["parameters"] = params;
            return fn;
        };

        QJsonArray decls;
        decls.append(makeTool("scan_device_interfaces",
            "Scans all active connections: ADB, Fastboot, MTP (WPD), Modem COM USB ports, Qualcomm EDL 9008, MediaTek BROM/Preloader, Unisoc SPD, and driver errors.",
            QJsonObject(), {}));

        decls.append(makeTool("inspect_mtp_device",
            "Inspects connected MTP/WPD mobile devices (VID/PID, model, lock state, paired COM port).",
            QJsonObject(), {}));

        decls.append(makeTool("probe_com_port_info",
            "Classifies USB COM ports via VID/PID and safely probes AT info ONLY on AT modem ports.",
            QJsonObject(), {}));

        decls.append(makeTool("capture_screen_and_ui",
            "Captures a live screenshot of the Android device over ADB (sent as an image to your Vision input) AND dumps clickable UI hierarchy text/bounds so you can see errors and tap exact coordinates using run_adb_command('shell input tap x y').",
            QJsonObject{{"reason", prop("STRING", "Short Arabic reason.")}}, {"reason"}));

        decls.append(makeTool("run_adb_command",
            "Executes an ADB command without leading 'adb' (supports getprop, logcat, dumpsys, pm, settings, input tap/text/keyevent, reboot).",
            QJsonObject{
                {"args", prop("STRING", "ADB arguments.")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"args", "reason"}));

        decls.append(makeTool("run_fastboot_command",
            "Executes a Fastboot command without leading 'fastboot' (e.g. 'getvar all', 'set_active a', 'reboot').",
            QJsonObject{
                {"args", prop("STRING", "Fastboot arguments.")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"args", "reason"}));

        decls.append(makeTool("send_serial_at_command",
            "Sends an AT command to a USB Modem COM port (never use on EDL 9008 or MTK BROM binary ports).",
            QJsonObject{
                {"com_port", prop("STRING", "COM port like 'COM5'.")},
                {"command", prop("STRING", "AT command like 'AT+DEVCONINFO'.")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"com_port", "command", "reason"}));

        decls.append(makeTool("manage_usb_driver",
            "Lists driver errors or restarts a hung USB/COM/MTP instance.",
            QJsonObject{
                {"action", prop("STRING", "'list' or 'restart'.")},
                {"hardware_id", prop("STRING", "Instance ID when action is 'restart'.")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"action", "reason"}));

        decls.append(makeTool("run_mtk_engine",
            "Runs mtkclient (mtk.py) for MediaTek BROM/Preloader devices: e.g. 'printgpt', 'r nvram,nvdata out1,out2', 'e frp', 'da seccfg unlock'.",
            QJsonObject{
                {"args", prop("STRING", "Arguments passed to mtk.py.")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"args", "reason"}));

        decls.append(makeTool("match_and_run_edl",
            "Matches a Qualcomm Firehose loader from DataFiles/loaders_index.json using hwid/pkhash/model, and optionally runs bkerler/edl with that loader.",
            QJsonObject{
                {"action", prop("STRING", "'match_only' or 'run_edl'.")},
                {"hwid", prop("STRING", "Optional 16-hex HW_ID.")},
                {"pkhash", prop("STRING", "Optional PK_HASH (first 16 hex chars).")},
                {"model", prop("STRING", "Optional device model code like 'PD1818'.")},
                {"edl_args", prop("STRING", "Optional edl.py arguments when action='run_edl' (e.g. 'printgpt').")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"action", "reason"}));

        decls.append(makeTool("uad_lookup_and_manage",
            "Consults DataFiles/uad_lists.json to check package safety (Recommended/Advanced/Expert/Unsafe) or audits/restores/disables packages on the device.",
            QJsonObject{
                {"action", prop("STRING", "'lookup', 'audit_device', 'disable', 'restore', or 'uninstall'.")},
                {"package", prop("STRING", "Package name (required except for 'audit_device').")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"action", "reason"}));

        decls.append(makeTool("extract_payload_or_abe",
            "Extracts images (boot,init_boot,vbmeta) from payload.bin via payload_dumper.py OR unpacks encrypted .ab backups via abe.jar.",
            QJsonObject{
                {"engine", prop("STRING", "'payload_dumper' or 'abe_unpack'.")},
                {"input_path", prop("STRING", "Path to payload.bin or .ab file.")},
                {"output_path", prop("STRING", "Output directory (for payload) or .tar path (for abe).")},
                {"extra", prop("STRING", "Comma-separated partitions (e.g. 'boot,vbmeta') OR backup password for ABE.")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"engine", "input_path", "output_path", "reason"}));

        decls.append(makeTool("save_repair_playbook",
            "Saves a proven, successful repair solution into DataFiles/ai_playbooks.json so future sessions remember it automatically.",
            QJsonObject{
                {"title", prop("STRING", "Short Arabic title of the issue/model.")},
                {"symptom", prop("STRING", "Observed symptom or error.")},
                {"solution_steps", prop("STRING", "Verified repair steps/commands that solved it.")}
            }, {"title", "symptom", "solution_steps"}));

        decls.append(makeTool("run_plugin",
            "Runs a dynamically installed user plugin from Plugins/ by its plugin_id with optional CLI arguments.",
            QJsonObject{
                {"plugin_id", prop("STRING", "Exact plugin_id listed in the Plugins section of the system prompt.")},
                {"args", prop("STRING", "Optional CLI arguments string (e.g. '--section battery').")},
                {"reason", prop("STRING", "Short Arabic explanation.")}
            }, {"plugin_id", "reason"}));

        return decls;
    }

    QString loadPlaybooksSummary() const {
        QFile f(LabRuntimeManager::instance().playbooksJson());
        if (!f.open(QIODevice::ReadOnly)) return QString();
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        QJsonArray arr = doc.object().value("playbooks").toArray();
        if (arr.isEmpty()) return QString();

        QString out = "\n\n[ذاكرة الحلول المجربة المحفوظة محلياً في المختبر]:\n";
        int start = qMax(0, arr.size() - 12);
        for (int i = start; i < arr.size(); ++i) {
            QJsonObject o = arr[i].toObject();
            out += QString("- %1 | العَرَض: %2 | الحل: %3\n")
                       .arg(o.value("title").toString(), o.value("symptom").toString(), o.value("solution_steps").toString());
        }
        return out;
    }

    QString buildSystemPrompt() const {
        return
            "أنت العقل المدبّر ومهندس الصيانة الذاتي داخل المختبر الشخصي (AbdullahTool Lab Edition).\n"
            "تملك 13 أداة فعلية تربط بين: ADB / Fastboot / MTP / COM AT / Vision (رؤية شاشة الهاتف) / MediaTek mtkclient / Qualcomm EDL & Auto-Loader / UAD Debloater / Payload Dumper / ABE Java / ذاكرة Playbooks.\n"
            "قواعد العمل الصارمة:\n"
            "1. ابدأ دائماً بفحص الوضع الحقيقي للجهاز عبر `scan_device_interfaces`.\n"
            "2. إذا احتجت لرؤية ما يظهر على شاشة الهاتف أو التفاعل مع نافذة أو إعدادات، استخدم `capture_screen_and_ui`؛ سأرسل لك صورة الشاشة وإحداثيات الأزرار.\n"
            "3. قبل تعطيل أو حذف أي تطبيق نظام، استشر `uad_lookup_and_manage` للتحقق من تصنيف UAD وتجنب حزم `Unsafe`.\n"
            "4. مع أجهزة MediaTek في وضع BROM/Preloader استخدم `run_mtk_engine` (وابدأ بـ `printgpt` أو النسخ الاحتياطي قبل أي تعديل).\n"
            "5. مع أجهزة Qualcomm في وضع 9008 استخدم `match_and_run_edl` لمطابقة اللودر الصحيح تلقائياً من `loaders_index.json`.\n"
            "6. عندما تنجح في حل مشكلة معقدة ومجربة، احفظ خلاصتها في الذاكرة المحلية عبر `save_repair_playbook`.\n"
            "7. قدّم تقاريرك بالعربية بوضوح: [الوضع المكتشف]، [التحليل والأدلة]، [الإصلاح المنفذ]، و[النتيجة النهائية]."
            + loadPlaybooksSummary()
            + LabPluginRegistry::instance().buildAiPluginsPromptBlock();
    }

    // --- بدء طلب جديد ---
    void startUserRequest(const QString &promptText) {
        if (isGeminiProvider() && apiKeyInput->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, "مفتاح API مطلوب", "يرجى إدخال مفتاح Gemini API أولاً (أو التبديل إلى Ollama المحلي).");
            return;
        }
        saveSettings();
        appendChat("أنت", promptText, "#6DD58C");

        QString enriched = promptText;
        if (!m_lastLiveSnapshot.isEmpty()) {
            enriched += "\n\n[لقطة المنافذ الحية من ويندوز الآن]:\n" + m_lastLiveSnapshot;
        }

        // تحديث تاريخ Gemini
        QJsonObject gUser;
        gUser["role"] = "user";
        gUser["parts"] = QJsonArray({QJsonObject{{"text", enriched}}});
        m_geminiHistory.append(gUser);

        // تحديث تاريخ OpenAI
        QJsonObject oUser;
        oUser["role"] = "user";
        oUser["content"] = enriched;
        m_openaiHistory.append(oUser);

        m_loopStepCount = 0;
        setBusyState(true, "⏳ جاري التحليل والتواصل مع الوكيل...");
        sendNextLlmRequest();
    }

    void sendNextLlmRequest() {
        if (!m_isRunning) return;
        if (++m_loopStepCount > kMaxLoopSteps) {
            appendChat("النظام", "⚠️ تم الوصول للحد الأقصى لخطوات هذه الدورة (16 خطوة).", "#FCD34D");
            setBusyState(false, "● جاهز");
            return;
        }
        if (isGeminiProvider()) sendGeminiRequest();
        else sendOpenAiCompatibleRequest();
    }

    // --- إرسال الطلب إلى Gemini API (يدعم Vision + Function Calling) ---
    void sendGeminiRequest() {
        QString apiKey = apiKeyInput->text().trimmed();
        apiKey.remove(QRegularExpression("\\s+"));

        QString model = modelCombo->currentText().trimmed();
        model.remove(QRegularExpression("\\s+"));
        if (model.startsWith("models/")) model = model.mid(7);
        if (model.isEmpty()) model = "gemini-4-hydrogen";

        QString urlStr = QString("https://generativelanguage.googleapis.com/v1beta/models/%1:generateContent?key=%2")
                             .arg(model, apiKey);

        QJsonObject body;
        body["system_instruction"] = QJsonObject{{"parts", QJsonArray({QJsonObject{{"text", buildSystemPrompt()}}})}};
        body["contents"] = m_geminiHistory;
        body["tools"] = QJsonArray({QJsonObject{{"function_declarations", buildUnifiedToolDeclarations(false)}}});

        QNetworkRequest req{QUrl(urlStr)};
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        req.setTransferTimeout(65000);

        setBusyState(true, QString("🧠 Gemini يفحص ويخطط (خطوة %1)...").arg(m_loopStepCount));
        QNetworkReply *reply = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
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
                appendChat("خطأ API", root.value("error").toObject().value("message").toString(QString::fromUtf8(raw)), "#F2B8B5");
                setBusyState(false, "✖ خطأ API");
                return;
            }
            QJsonArray cands = root.value("candidates").toArray();
            if (cands.isEmpty()) {
                appendChat("الوكيل", "لم يرد النموذج بنتيجة صالحة.", "#FCD34D");
                setBusyState(false, "● جاهز");
                return;
            }

            QJsonObject modelContent = cands[0].toObject().value("content").toObject();
            m_geminiHistory.append(modelContent);

            m_pendingCalls.clear();
            m_collectedGeminiParts = QJsonArray();
            m_pendingVisionJpeg.clear();

            for (const QJsonValue &pv : modelContent.value("parts").toArray()) {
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

            if (m_pendingCalls.isEmpty()) setBusyState(false, "✔ اكتملت المهمة");
            else processNextPendingToolCall();
        });
    }

    // --- إرسال الطلب إلى OpenAI-Compatible API (DeepSeek / OpenRouter / Groq / Ollama) ---
    void sendOpenAiCompatibleRequest() {
        QString urlStr = baseUrlInput->text().trimmed();
        urlStr.remove(QRegularExpression("\\s+"));
        if (urlStr.isEmpty()) urlStr = "http://localhost:11434/v1/chat/completions";

        QJsonArray msgs;
        msgs.append(QJsonObject{{"role", "system"}, {"content", buildSystemPrompt()}});
        for (const QJsonValue &m : m_openaiHistory) msgs.append(m);

        QJsonArray toolsArr;
        for (const QJsonValue &fnVal : buildUnifiedToolDeclarations(true)) {
            toolsArr.append(QJsonObject{{"type", "function"}, {"function", fnVal.toObject()}});
        }

        QJsonObject body;
        body["model"] = modelCombo->currentText().trimmed();
        body["messages"] = msgs;
        body["tools"] = toolsArr;
        body["tool_choice"] = "auto";

        QNetworkRequest req{QUrl(urlStr)};
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QString key = apiKeyInput->text().trimmed();
        key.remove(QRegularExpression("\\s+"));
        if (!key.isEmpty()) {
            req.setRawHeader("Authorization", ("Bearer " + key).toUtf8());
        }
        req.setTransferTimeout(90000);

        setBusyState(true, QString("🧠 المزود يفحص ويخطط (خطوة %1)...").arg(m_loopStepCount));
        QNetworkReply *reply = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));

        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            QByteArray raw = reply->readAll();
            QNetworkReply::NetworkError netErr = reply->error();
            QString errStr = reply->errorString();
            reply->deleteLater();
            if (!m_isRunning) return;

            QJsonDocument doc = QJsonDocument::fromJson(raw);
            if (netErr != QNetworkReply::NoError && !doc.isObject()) {
                appendChat("خطأ اتصال", "تعذر الاتصال بـ " + baseUrlInput->text() + ": " + errStr, "#F2B8B5");
                setBusyState(false, "✖ خطأ اتصال");
                return;
            }
            QJsonObject root = doc.object();
            if (root.contains("error")) {
                QJsonValue ev = root.value("error");
                QString msg = ev.isObject() ? ev.toObject().value("message").toString() : ev.toString();
                appendChat("خطأ API", msg.isEmpty() ? QString::fromUtf8(raw) : msg, "#F2B8B5");
                setBusyState(false, "✖ خطأ API");
                return;
            }

            QJsonArray choices = root.value("choices").toArray();
            if (choices.isEmpty()) {
                appendChat("الوكيل", "لم يرد النموذج بنتيجة صالحة.", "#FCD34D");
                setBusyState(false, "● جاهز");
                return;
            }

            QJsonObject assistantMsg = choices[0].toObject().value("message").toObject();
            m_openaiHistory.append(assistantMsg);

            QString txt = assistantMsg.value("content").toString().trimmed();
            if (!txt.isEmpty()) appendChat("مهندس الإصلاح AI", txt, "#A8C7FA");

            m_pendingCalls.clear();
            m_collectedOpenAiToolMsgs = QJsonArray();
            m_pendingVisionJpeg.clear();

            for (const QJsonValue &tcVal : assistantMsg.value("tool_calls").toArray()) {
                QJsonObject tc = tcVal.toObject();
                QJsonObject fn = tc.value("function").toObject();
                PendingToolCall call;
                call.callId = tc.value("id").toString("call_1");
                call.name = fn.value("name").toString();
                QJsonValue argVal = fn.value("arguments");
                if (argVal.isString()) {
                    call.args = QJsonDocument::fromJson(argVal.toString().toUtf8()).object();
                } else if (argVal.isObject()) {
                    call.args = argVal.toObject();
                }
                call.reason = call.args.value("reason").toString("فحص أو إصلاح الجهاز");
                call.risk = classifyCommandRisk(call.name, call.args);
                m_pendingCalls.append(call);
            }

            if (m_pendingCalls.isEmpty()) setBusyState(false, "✔ اكتملت المهمة");
            else processNextPendingToolCall();
        });
    }

    // --- معالجة طابور الأدوات وحاجز الأمان ---
    void processNextPendingToolCall() {
        if (!m_isRunning) return;

        if (m_pendingCalls.isEmpty()) {
            if (isGeminiProvider()) {
                // إرفاق صورة الشاشة (Vision) إن تم التقاطها في هذه الدورة
                if (!m_pendingVisionJpeg.isEmpty()) {
                    QJsonObject imgPart;
                    imgPart["inline_data"] = QJsonObject{
                        {"mime_type", "image/jpeg"},
                        {"data", QString::fromLatin1(m_pendingVisionJpeg.toBase64())}
                    };
                    m_collectedGeminiParts.append(imgPart);
                    m_pendingVisionJpeg.clear();
                }
                m_geminiHistory.append(QJsonObject{{"role", "user"}, {"parts", m_collectedGeminiParts}});
            } else {
                for (const QJsonValue &tm : m_collectedOpenAiToolMsgs) {
                    m_openaiHistory.append(tm);
                }
                if (!m_pendingVisionJpeg.isEmpty()) {
                    QString dataUri = "data:image/jpeg;base64," + QString::fromLatin1(m_pendingVisionJpeg.toBase64());
                    QJsonArray visionParts;
                    visionParts.append(QJsonObject{{"type", "text"}, {"text", "هذه لقطة الشاشة الحية الملتقطة من الهاتف الآن:"}});
                    visionParts.append(QJsonObject{{"type", "image_url"}, {"image_url", QJsonObject{{"url", dataUri}}}});
                    m_openaiHistory.append(QJsonObject{{"role", "user"}, {"content", visionParts}});
                    m_pendingVisionJpeg.clear();
                }
            }
            sendNextLlmRequest();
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
                ? "🚨 تحذير حرج (مسح / تفليش / تعديل معالج) — يتطلب موافقتك الصريحة:"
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
        recordToolOutput(call, "REJECTED_BY_USER: User declined this command. Propose a safer alternative.");
        processNextPendingToolCall();
    }

    void recordToolOutput(const PendingToolCall &call, const QString &output) {
        if (isGeminiProvider()) {
            QJsonObject fnResp{{"name", call.name}, {"response", QJsonObject{{"result", output}}}};
            m_collectedGeminiParts.append(QJsonObject{{"functionResponse", fnResp}});
        } else {
            m_collectedOpenAiToolMsgs.append(QJsonObject{
                {"role", "tool"},
                {"tool_call_id", call.callId},
                {"content", output}
            });
        }
    }

    QString formatToolCallForDisplay(const PendingToolCall &c) const {
        if (c.name == "scan_device_interfaces") return "scan_device_interfaces() [ADB + Fastboot + MTP + COM + BROM + EDL]";
        if (c.name == "inspect_mtp_device") return "inspect_mtp_device()";
        if (c.name == "probe_com_port_info") return "probe_com_port_info()";
        if (c.name == "capture_screen_and_ui") return "capture_screen_and_ui() [Vision Screenshot + UI Tree]";
        if (c.name == "run_adb_command") return "adb " + c.args.value("args").toString();
        if (c.name == "run_fastboot_command") return "fastboot " + c.args.value("args").toString();
        if (c.name == "send_serial_at_command") return QString("[%1] %2").arg(c.args.value("com_port").toString(), c.args.value("command").toString());
        if (c.name == "manage_usb_driver") return QString("driver %1 %2").arg(c.args.value("action").toString(), c.args.value("hardware_id").toString());
        if (c.name == "run_mtk_engine") return "mtk.py " + c.args.value("args").toString();
        if (c.name == "match_and_run_edl") return QString("edl[%1] hwid=%2 pk=%3 args=%4").arg(
            c.args.value("action").toString(), c.args.value("hwid").toString(), c.args.value("pkhash").toString(), c.args.value("edl_args").toString());
        if (c.name == "uad_lookup_and_manage") return QString("UAD %1 %2").arg(c.args.value("action").toString(), c.args.value("package").toString());
        if (c.name == "extract_payload_or_abe") return QString("%1 -> %2").arg(c.args.value("engine").toString(), c.args.value("input_path").toString());
        if (c.name == "save_repair_playbook") return "save_repair_playbook(" + c.args.value("title").toString() + ")";
        if (c.name == "run_plugin") return QString("plugin[%1] %2").arg(c.args.value("plugin_id").toString(), c.args.value("args").toString());
        return c.name;
    }

    void executeAndRecordToolCall(const PendingToolCall &call) {
        QString displayCmd = formatToolCallForDisplay(call);
        setBusyState(true, "⚙️ تنفيذ: " + call.name);
        appendChat("تنفيذ تلقائي ⚙️", displayCmd + "\n(" + call.reason + ")", "#FCD34D");
        logToMain("تنفيذ: " + displayCmd, "INFO");

        QString output;
        if (call.name == "scan_device_interfaces") output = execScanAllInterfaces();
        else if (call.name == "inspect_mtp_device") output = execInspectMtpDevices();
        else if (call.name == "probe_com_port_info") output = execProbeComUsbPorts();
        else if (call.name == "capture_screen_and_ui") output = execCaptureScreenAndUi();
        else if (call.name == "run_adb_command") output = execProcessSync(activeAdbPath(), QProcess::splitCommand(call.args.value("args").toString()), 25000);
        else if (call.name == "run_fastboot_command") output = execProcessSync(LabRuntimeManager::instance().fastbootExe(), QProcess::splitCommand(call.args.value("args").toString()), 25000);
        else if (call.name == "send_serial_at_command") output = execSerialAtCommand(call.args.value("com_port").toString(), call.args.value("command").toString());
        else if (call.name == "manage_usb_driver") output = execDriverUtility(call.args.value("action").toString(), call.args.value("hardware_id").toString());
        else if (call.name == "run_mtk_engine") output = execMtkEngine(call.args.value("args").toString());
        else if (call.name == "match_and_run_edl") output = execMatchAndRunEdl(call.args);
        else if (call.name == "uad_lookup_and_manage") output = execUadTool(call.args);
        else if (call.name == "extract_payload_or_abe") output = execPayloadOrAbe(call.args);
        else if (call.name == "save_repair_playbook") output = execSavePlaybook(call.args);
        else if (call.name == "run_plugin") output = LabPluginRegistry::instance().executePluginSync(
            call.args.value("plugin_id").toString(), call.args.value("args").toString());
        else output = "ERROR: Unknown tool " + call.name;

        if (output.size() > 12000) {
            output = output.left(6000) + "\n... [تم اختصار الوسط] ...\n" + output.right(5500);
        }
        logToMain("نتيجة " + call.name + ": " + output.left(280), "OUTPUT");
        recordToolOutput(call, output);
    }

    QString execProcessSync(const QString &program, const QStringList &args, int timeoutMs = 20000, const QString &workDir = QString()) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
        if (!workDir.isEmpty() && QDir(workDir).exists()) p.setWorkingDirectory(workDir);
        p.start(program, args);
        if (!p.waitForStarted(3500)) return "ERROR: Failed to start " + program;
        if (!p.waitForFinished(timeoutMs)) {
            p.kill();
            return "ERROR: Timed out after " + QString::number(timeoutMs / 1000) + "s.\n" + QString::fromUtf8(p.readAll());
        }
        QString out = QString::fromUtf8(p.readAll()).trimmed();
        return out.isEmpty() ? QString("(ExitCode=%1, no output)").arg(p.exitCode()) : out;
    }

    // --- أداة الرؤية: التقاط صورة الشاشة + شجرة UI ---
    QString execCaptureScreenAndUi() {
        QString adb = activeAdbPath();
        QProcess cap;
        cap.start(adb, {"exec-out", "screencap", "-p"});
        if (!cap.waitForFinished(12000)) {
            cap.kill();
            return "ERROR: screencap timed out. Is the device connected via ADB?";
        }
        QByteArray pngBytes = cap.readAllStandardOutput();
        QImage img;
        bool imgOk = img.loadFromData(pngBytes, "PNG");
        QString report;

        if (imgOk) {
            int origW = img.width(), origH = img.height();
            QImage scaled = (origW > 720) ? img.scaledToWidth(720, Qt::SmoothTransformation) : img;
            QByteArray jpgBytes;
            QBuffer buf(&jpgBytes);
            buf.open(QIODevice::WriteOnly);
            scaled.save(&buf, "JPEG", 78);
            m_pendingVisionJpeg = jpgBytes;
            report += QString("SCREENSHOT_CAPTURED: Original=%1x%2 (attached as JPEG image to your Vision input).\n").arg(origW).arg(origH);
        } else {
            report += "SCREENSHOT_FAILED: Could not decode PNG from ADB (screen may be secure/FLAG_SECURE or ADB disconnected).\n";
        }

        // سحب شجرة عناصر الواجهة (Text + Bounds) لتمكين الضغط الدقيق بالإحداثيات
        execProcessSync(adb, {"shell", "uiautomator", "dump", "/sdcard/_at_ui.xml"}, 10000);
        QString uiXml = execProcessSync(adb, {"shell", "cat", "/sdcard/_at_ui.xml"}, 6000);
        execProcessSync(adb, {"shell", "rm", "-f", "/sdcard/_at_ui.xml"}, 3000);

        QRegularExpression nodeRx("text=\"([^\"]*)\"[^>]*content-desc=\"([^\"]*)\"[^>]*bounds=\"(\\[\\d+,\\d+\\]\\[\\d+,\\d+\\])\"");
        QStringList elements;
        auto it = nodeRx.globalMatch(uiXml);
        while (it.hasNext() && elements.size() < 70) {
            auto m = it.next();
            QString t = m.captured(1).trimmed();
            QString d = m.captured(2).trimmed();
            QString b = m.captured(3);
            if (!t.isEmpty() || !d.isEmpty()) {
                elements << QString("[%1] text='%2' desc='%3'").arg(b, t, d);
            }
        }
        report += "UI_ELEMENTS:\n" + (elements.isEmpty() ? "(No readable UI nodes)" : elements.join("\n"));
        return report;
    }

    // --- أداة MediaTek (mtkclient) ---
    QString execMtkEngine(const QString &argsStr) {
        auto &rm = LabRuntimeManager::instance();
        if (rm.mtkScript().isEmpty()) return "ERROR: Engines/mtkclient/mtk.py not found.";
        QStringList args = {rm.mtkScript()};
        args.append(QProcess::splitCommand(argsStr));
        return execProcessSync(rm.pythonExe(), args, 60000, QFileInfo(rm.mtkScript()).absolutePath());
    }

    // --- أداة Qualcomm EDL + المطابقة التلقائية للودر ---
    QString execMatchAndRunEdl(const QJsonObject &a) {
        auto &rm = LabRuntimeManager::instance();
        QString action = a.value("action").toString("match_only").toLower();
        auto match = rm.findMatchingQualcommLoader(a.value("hwid").toString(),
                                                   a.value("pkhash").toString(),
                                                   a.value("model").toString());

        QString report;
        if (match.found) {
            report += QString("LOADER_MATCHED: %1\nReason: %2\nVendor: %3 | Memory: %4\nLocalPath: %5\nDownloadUrl: %6\n")
                          .arg(match.filename, match.matchReason, match.vendor, match.memory,
                               match.localPath.isEmpty() ? "(not downloaded locally)" : match.localPath,
                               match.downloadUrl);
        } else {
            report += "LOADER_NOT_FOUND in DataFiles/loaders_index.json.\n";
        }

        if (action == "run_edl") {
            if (rm.edlScript().isEmpty()) {
                return report + "ERROR: Engines/edl/edl.py not installed yet.";
            }
            QStringList args = {rm.edlScript()};
            args.append(QProcess::splitCommand(a.value("edl_args").toString("printgpt")));
            if (match.found && !match.localPath.isEmpty()) {
                args << ("--loader=" + match.localPath);
            }
            report += "\n--- EDL OUTPUT ---\n";
            report += execProcessSync(rm.pythonExe(), args, 60000, QFileInfo(rm.edlScript()).absolutePath());
        }
        return report;
    }

    // --- أداة UAD (التحقق من أمان الحزم وإدارتها) ---
    QString execUadTool(const QJsonObject &a) {
        auto &rm = LabRuntimeManager::instance();
        QString act = a.value("action").toString("lookup").toLower();
        QString pkg = a.value("package").toString().trimmed();

        QFile f(rm.uadListsJson());
        QJsonObject db;
        if (f.open(QIODevice::ReadOnly)) {
            db = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
        }

        if (act == "lookup") {
            if (!db.contains(pkg)) return "UNLISTED: Package not found in uad_lists.json -> " + pkg;
            QJsonObject o = db.value(pkg).toObject();
            return QString("Package: %1\nCategory: %2\nSafety: %3\nDescription: %4")
                .arg(pkg, o.value("list").toString(), o.value("removal").toString(), o.value("description").toString());
        }

        if (act == "audit_device") {
            QString raw = execProcessSync(activeAdbPath(), {"shell", "pm", "list", "packages"}, 10000);
            QStringList rec, adv, uns;
            for (const QString &l : raw.split('\n', Qt::SkipEmptyParts)) {
                QString p = l.trimmed();
                if (!p.startsWith("package:")) continue;
                p = p.mid(8).trimmed();
                if (!db.contains(p)) continue;
                QString lvl = db.value(p).toObject().value("removal").toString();
                if (lvl == "Recommended") rec << p;
                else if (lvl == "Advanced") adv << p;
                else if (lvl == "Unsafe") uns << p;
            }
            return QString("UAD Audit Summary:\nRecommended (%1): %2\n\nAdvanced (%3): %4\n\nUnsafe count: %5")
                .arg(rec.size()).arg(rec.mid(0, 60).join(", "))
                .arg(adv.size()).arg(adv.mid(0, 40).join(", "))
                .arg(uns.size());
        }

        if (pkg.isEmpty()) return "ERROR: Package name is required.";
        if (act == "disable") return execProcessSync(activeAdbPath(), {"shell", "pm", "disable-user", "--user", "0", pkg}, 8000);
        if (act == "uninstall") return execProcessSync(activeAdbPath(), {"shell", "pm", "uninstall", "-k", "--user", "0", pkg}, 8000);
        if (act == "restore") {
            QString r1 = execProcessSync(activeAdbPath(), {"shell", "cmd", "package", "install-existing", pkg}, 8000);
            QString r2 = execProcessSync(activeAdbPath(), {"shell", "pm", "enable", pkg}, 6000);
            return r1 + "\n" + r2;
        }
        return "ERROR: Unsupported UAD action.";
    }

    // --- أداة Payload Dumper و ABE ---
    QString execPayloadOrAbe(const QJsonObject &a) {
        auto &rm = LabRuntimeManager::instance();
        QString eng = a.value("engine").toString().toLower();
        QString inP = a.value("input_path").toString().trimmed();
        QString outP = a.value("output_path").toString().trimmed();
        QString extra = a.value("extra").toString().trimmed();

        if (eng == "payload_dumper") {
            if (rm.payloadDumperScript().isEmpty()) return "ERROR: payload_dumper.py not found.";
            QDir().mkpath(outP);
            QStringList args = {rm.payloadDumperScript(), "--out", outP};
            if (!extra.isEmpty()) args << "--images" << extra;
            args << inP;
            return execProcessSync(rm.pythonExe(), args, 120000, QFileInfo(rm.payloadDumperScript()).absolutePath());
        }
        if (eng == "abe_unpack") {
            if (rm.abeJar().isEmpty()) return "ERROR: Binaries/abe.jar not found.";
            QStringList args = {"-jar", rm.abeJar(), "unpack", inP, outP};
            if (!extra.isEmpty()) args << extra;
            return execProcessSync(rm.javaExe(), args, 60000);
        }
        return "ERROR: Unknown engine " + eng;
    }

    // --- أداة حفظ الخبرة المحلية في ai_playbooks.json ---
    QString execSavePlaybook(const QJsonObject &a) {
        QString path = LabRuntimeManager::instance().playbooksJson();
        QJsonObject root;
        QFile rf(path);
        if (rf.open(QIODevice::ReadOnly)) {
            root = QJsonDocument::fromJson(rf.readAll()).object();
            rf.close();
        }
        QJsonArray arr = root.value("playbooks").toArray();
        arr.append(QJsonObject{
            {"saved_at", QDateTime::currentDateTime().toString(Qt::ISODate)},
            {"title", a.value("title").toString()},
            {"symptom", a.value("symptom").toString()},
            {"solution_steps", a.value("solution_steps").toString()}
        });
        root["schema_version"] = 1;
        root["playbooks"] = arr;

        QFile wf(path);
        if (!wf.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            return "ERROR: Could not write playbooks file.";
        }
        wf.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        wf.close();
        return "SAVED_OK: Playbook stored in DataFiles/ai_playbooks.json (total=" + QString::number(arr.size()) + ").";
    }

    // --- أدوات الفحص والاتصال الأساسية (ADB / Fastboot / MTP / COM AT / Drivers) ---
    QString execScanAllInterfaces() {
        QString report;
        report += "=== 1. ADB DEVICES ===\n" + execProcessSync(activeAdbPath(), {"devices", "-l"}, 5000) + "\n\n";
        report += "=== 2. FASTBOOT DEVICES ===\n" + execProcessSync(LabRuntimeManager::instance().fastbootExe(), {"devices"}, 5000) + "\n\n";
        report += "=== 3. MTP (WPD) + COM USB + BROM / EDL / MODEM ===\n";
        QString psScript = R"PS(
Get-CimInstance Win32_PnPEntity | Where-Object {
    ($_.PNPClass -in @('Ports','Modem','WPD','AndroidUsbDeviceClass','USBDevice') -or
     $_.Name -match 'COM\d+|MTP|ADB|Fastboot|Qualcomm|9008|MediaTek|MTK|PreLoader|BROM|Samsung|Vivo|Xiaomi|Android|Spreadtrum|Unisoc' -or
     $_.ConfigManagerErrorCode -ne 0) -and ($_.DeviceID -notmatch 'ACPI\\PNP0501')
} | Select-Object PNPClass, Name, Manufacturer, Status, ConfigManagerErrorCode, DeviceID | Format-List | Out-String -Width 200
)PS";
        report += execProcessSync("powershell", {"-NoProfile", "-Command", psScript}, 10000);
        return report;
    }

    QString execInspectMtpDevices() {
        QString psScript = R"PS(
Write-Output '--- [WPD / MTP DEVICES] ---'
$wpd = Get-CimInstance Win32_PnPEntity | Where-Object { $_.PNPClass -eq 'WPD' -or $_.Name -match 'MTP' }
if (-not $wpd) { Write-Output 'NO_MTP_DEVICE_FOUND' } else {
    foreach ($d in $wpd) {
        Write-Output "Name: $($d.Name) | Mfr: $($d.Manufacturer) | Status: $($d.Status) | ERR=$($d.ConfigManagerErrorCode)"
        Write-Output "DeviceID: $($d.DeviceID)"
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
            $lockState = if ($subCount -gt 0) { "UNLOCKED_ACCESSIBLE ($subCount roots)" } else { "LOCKED_OR_NO_FILE_TRANSFER" }
            Write-Output "ShellDevice: $($item.Name) | State: $lockState"
        }
    }
} catch { Write-Output "ShellQueryError: $($_.Exception.Message)" }
)PS";
        return execProcessSync("powershell", {"-NoProfile", "-Command", psScript}, 10000);
    }

    QString execProbeComUsbPorts() {
        QString psScript = R"PS(
$ports = Get-CimInstance Win32_PnPEntity | Where-Object {
    ($_.PNPClass -in @('Ports','Modem') -or $_.Name -match '\(COM\d+\)') -and ($_.DeviceID -notmatch 'ACPI\\PNP0501')
}
foreach ($p in $ports) { Write-Output "$($p.Name)|$($p.DeviceID)|$($p.Status)|ERR=$($p.ConfigManagerErrorCode)" }
)PS";
        QString raw = execProcessSync("powershell", {"-NoProfile", "-Command", psScript}, 8000);
        if (raw.isEmpty() || raw.startsWith("(ExitCode=")) return "NO_USB_COM_PORTS_DETECTED";

        QString report;
        QRegularExpression comRx("\\((COM\\d+)\\)", QRegularExpression::CaseInsensitiveOption);
        for (const QString &line : raw.split('\n', Qt::SkipEmptyParts)) {
            QStringList cols = line.trimmed().split('|');
            QString name = cols.value(0), devId = cols.value(1), status = cols.value(2), errCode = cols.value(3);
            QString upper = (name + " " + devId).toUpper();
            QString modeClass = "Generic USB Serial / Modem";
            bool isBinary = false;

            if (upper.contains("VID_05C6&PID_9008") || upper.contains("9008")) { modeClass = "Qualcomm EDL 9008 (Binary)"; isBinary = true; }
            else if (upper.contains("VID_0E8D&PID_0003") || upper.contains("BROM")) { modeClass = "MediaTek BROM (Binary)"; isBinary = true; }
            else if (upper.contains("VID_0E8D&PID_2000") || upper.contains("PRELOADER")) { modeClass = "MediaTek PreLoader VCOM (Binary)"; isBinary = true; }
            else if (upper.contains("VID_1782") || upper.contains("UNISOC") || upper.contains("SPREADTRUM")) { modeClass = "Unisoc/SPD (Binary)"; isBinary = true; }
            else if (upper.contains("VID_04E8") || upper.contains("SAMSUNG")) modeClass = "Samsung USB Modem (AT)";
            else if (upper.contains("VID_2D95") || upper.contains("VIVO")) modeClass = "Vivo USB Modem (AT)";

            report += QString("Port: %1 | Mode: %2 | %3 (%4)\n  ID: %5\n").arg(name, modeClass, status, errCode, devId);
            auto m = comRx.match(name);
            if (m.hasMatch()) {
                QString comName = m.captured(1).toUpper();
                if (isBinary) report += "  AT_Probe: [Skipped safely - Binary port]\n";
                else if (errCode == "ERR=0") {
                    report += "  AT_ATI: " + execSerialAtCommand(comName, "ATI").replace('\n', ' ') + "\n";
                    QString di = execSerialAtCommand(comName, "AT+DEVCONINFO");
                    if (!di.contains("ERROR") && !di.contains("No response")) report += "  AT_DEVCONINFO: " + di.replace('\n', ' ') + "\n";
                }
            }
        }
        return report;
    }

    QString execSerialAtCommand(const QString &comPortRaw, const QString &atCmd) {
        QString port = comPortRaw.trimmed().toUpper();
        if (!port.startsWith("COM")) return "ERROR: Invalid COM port.";
        std::wstring winPath = L"\\\\.\\" + port.toStdWString();
        HANDLE hSerial = CreateFileW(winPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hSerial == INVALID_HANDLE_VALUE) return QString("ERROR: Cannot open %1 (Win32 %2)").arg(port).arg(GetLastError());

        DCB dcb{}; dcb.DCBlength = sizeof(dcb);
        if (GetCommState(hSerial, &dcb)) {
            dcb.BaudRate = CBR_115200; dcb.ByteSize = 8; dcb.StopBits = ONESTOPBIT; dcb.Parity = NOPARITY;
            dcb.fDtrControl = DTR_CONTROL_ENABLE; dcb.fRtsControl = RTS_CONTROL_ENABLE;
            SetCommState(hSerial, &dcb);
        }
        COMMTIMEOUTS to{}; to.ReadIntervalTimeout = 120; to.ReadTotalTimeoutConstant = 1500; to.ReadTotalTimeoutMultiplier = 10; to.WriteTotalTimeoutConstant = 1000;
        SetCommTimeouts(hSerial, &to);
        PurgeComm(hSerial, PURGE_RXCLEAR | PURGE_TXCLEAR);

        QByteArray payload = (atCmd.trimmed() + "\r\n").toUtf8();
        DWORD written = 0;
        WriteFile(hSerial, payload.constData(), static_cast<DWORD>(payload.size()), &written, nullptr);

        QByteArray resp; char buf[1024]; DWORD rd = 0;
        while (ReadFile(hSerial, buf, sizeof(buf) - 1, &rd, nullptr) && rd > 0) {
            resp.append(buf, static_cast<int>(rd));
            if (resp.contains("OK") || resp.contains("ERROR")) break;
        }
        CloseHandle(hSerial);
        QString s = QString::fromUtf8(resp).trimmed();
        return s.isEmpty() ? "(No response from " + port + ")" : s;
    }

    QString execDriverUtility(const QString &action, const QString &hwId) {
        QString devcon = LabRuntimeManager::instance().devconExe();
        if (action.toLower() == "list") {
            if (!devcon.isEmpty()) return execProcessSync(devcon, {"status", "*"}, 8000);
            return execProcessSync("powershell", {"-NoProfile", "-Command",
                "Get-CimInstance Win32_PnPEntity | Where-Object { $_.ConfigManagerErrorCode -ne 0 } | Select-Object Name, ConfigManagerErrorCode, DeviceID | Format-List"}, 8000);
        }
        if (action.toLower() == "restart" && !hwId.isEmpty()) {
            if (!devcon.isEmpty()) return execProcessSync(devcon, {"restart", hwId}, 10000);
            QString safeId = hwId; safeId.replace("'", "''");
            return execProcessSync("powershell", {"-NoProfile", "-Command",
                QString("Disable-PnpDevice -InstanceId '%1' -Confirm:$false; Start-Sleep -Seconds 1; Enable-PnpDevice -InstanceId '%1' -Confirm:$false").arg(safeId)}, 12000);
        }
        return "ERROR: Invalid driver arguments.";
    }
};
