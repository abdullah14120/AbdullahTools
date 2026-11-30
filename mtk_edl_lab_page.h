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
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <functional>

class MtkEdlLabPage : public QWidget {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    explicit MtkEdlLabPage(LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)) {
        buildUi();
    }

    ~MtkEdlLabPage() override {
        stopActiveEngine();
    }

private:
    LogCallback m_logger;
    QProcess *m_activeProc = nullptr;
    QLabel *m_statusBanner = nullptr;
    QPushButton *m_stopBtn = nullptr;

    // عناصر MediaTek
    QLineEdit *mtkCustomCmdInput = nullptr;
    QLineEdit *mtkPreloaderInput = nullptr;
    QLineEdit *mtkDaInput = nullptr;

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

    void setStatus(const QString &text, bool busy = false, bool isError = false) {
        m_statusBanner->setText(text);
        m_stopBtn->setEnabled(busy);
        if (isError) {
            m_statusBanner->setStyleSheet("background-color: #3C1919; color: #F2B8B5; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else if (busy) {
            m_statusBanner->setStyleSheet("background-color: #3C2F19; color: #FCD34D; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        } else {
            m_statusBanner->setStyleSheet("background-color: #0F5223; color: #6DD58C; border-radius: 8px; padding: 8px 14px; font-weight: bold;");
        }
    }

    void stopActiveEngine() {
        if (m_activeProc && m_activeProc->state() != QProcess::NotRunning) {
            m_activeProc->kill();
            m_activeProc->waitForFinished(1500);
            logMsg("⏹ تم إيقاف العملية الجارية يدوياً.", "WARN");
        }
    }

    void launchAsyncProcess(const QString &program, const QStringList &args,
                            const QString &workDir, const QString &taskTitle) {
        if (m_activeProc && m_activeProc->state() != QProcess::NotRunning) {
            QMessageBox::information(this, "عملية قيد التنفيذ", "يوجد محرك يعمل حالياً في مختبر المعالجات. أوقفه أولاً أو انتظر انتهاءه.");
            return;
        }

        m_activeProc = new QProcess(this);
        m_activeProc->setProcessEnvironment(LabRuntimeManager::instance().buildEnhancedEnvironment());
        if (!workDir.isEmpty() && QDir(workDir).exists()) {
            m_activeProc->setWorkingDirectory(workDir);
        }

        setStatus("⏳ جاري التنفيذ: " + taskTitle, true, false);
        logMsg("تشغيل: " + program + " " + args.join(" "), "INFO");

        connect(m_activeProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_activeProc) return;
            QString out = QString::fromUtf8(m_activeProc->readAllStandardOutput()).trimmed();
            for (const QString &l : out.split('\n', Qt::SkipEmptyParts)) {
                logMsg(l.trimmed(), "OUTPUT");
            }
        });

        connect(m_activeProc, &QProcess::readyReadStandardError, this, [this]() {
            if (!m_activeProc) return;
            QString err = QString::fromUtf8(m_activeProc->readAllStandardError()).trimmed();
            for (const QString &l : err.split('\n', Qt::SkipEmptyParts)) {
                logMsg(l.trimmed(), "WARN");
            }
        });

        connect(m_activeProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, taskTitle](int code, QProcess::ExitStatus) {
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

        m_statusBanner = new QLabel("● جاهز: اختر تبويب المعالج أو الأداة المطلوبة بالأسفل (تابع التفاصيل الحية في السجل السفلي).", card);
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
    // 1. تبويب MediaTek (mtkclient)
    // =========================================================================
    QStringList buildMtkBaseArgs(const QStringList &opArgs) const {
        auto &rm = LabRuntimeManager::instance();
        QStringList args;
        args << rm.mtkScript();
        QString pl = mtkPreloaderInput->text().trimmed();
        QString da = mtkDaInput->text().trimmed();
        if (!pl.isEmpty() && QFile::exists(pl)) args << "--preloader" << pl;
        if (!da.isEmpty() && QFile::exists(da)) args << "--loader" << da;
        args.append(opArgs);
        return args;
    }

    void runMtkOp(const QStringList &opArgs, const QString &title, bool askConfirm = false) {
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
        launchAsyncProcess(rm.pythonExe(), buildMtkBaseArgs(opArgs),
                           QFileInfo(rm.mtkScript()).absolutePath(), title);
    }

    QWidget* createMtkTab() {
        QWidget *w = new QWidget(this);
        QVBoxLayout *lay = new QVBoxLayout(w);
        lay->setSpacing(10);

        // ملفات Preloader و DA اختيارية
        QHBoxLayout *optRow = new QHBoxLayout();
        mtkPreloaderInput = new QLineEdit(w);
        mtkPreloaderInput->setPlaceholderText("ملف Preloader مخصص (اختياري - التلقائي يعمل لمعظم الأجهزة)...");
        QPushButton *browsePl = new QPushButton("📂 Preloader", w);
        browsePl->setProperty("class", "SecondaryBtn");
        connect(browsePl, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف Preloader", LabRuntimeManager::instance().appDir() + "/Engines/mtkclient/mtkclient/Loader/Preloader");
            if (!f.isEmpty()) mtkPreloaderInput->setText(f);
        });

        mtkDaInput = new QLineEdit(w);
        mtkDaInput->setPlaceholderText("ملف DA مخصص (اختياري)...");
        QPushButton *browseDa = new QPushButton("📂 DA", w);
        browseDa->setProperty("class", "SecondaryBtn");
        connect(browseDa, &QPushButton::clicked, this, [this]() {
            QString f = QFileDialog::getOpenFileName(this, "اختر ملف Download Agent (DA)", LabRuntimeManager::instance().appDir() + "/Engines/mtkclient/mtkclient/Loader");
            if (!f.isEmpty()) mtkDaInput->setText(f);
        });

        optRow->addWidget(mtkPreloaderInput, 1);
        optRow->addWidget(browsePl);
        optRow->addWidget(mtkDaInput, 1);
        optRow->addWidget(browseDa);
        lay->addLayout(optRow);

        // الصف الأول: القراءة والنسخ الاحتياطي الآمن
        QHBoxLayout *r1 = new QHBoxLayout();
        QPushButton *btnGpt = new QPushButton("📋 قراءة جدول الأقسام (printgpt)", w);
        btnGpt->setProperty("class", "ActionBtn");
        connect(btnGpt, &QPushButton::clicked, this, [this]() {
            runMtkOp({"printgpt"}, "قراءة جدول أقسام MediaTek (GPT)");
        });

        QPushButton *btnBackupSec = new QPushButton("💾 سحب احتياطي للأقسام الحساسة (nvram/nvdata/seccfg)", w);
        btnBackupSec->setProperty("class", "ActionBtn");
        connect(btnBackupSec, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString dumpDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/MTK_Sec_" + ts;
            QDir().mkpath(dumpDir);
            runMtkOp({"r", "nvram,nvdata,seccfg,proinfo",
                      dumpDir + "/nvram.bin," + dumpDir + "/nvdata.bin," + dumpDir + "/seccfg.bin," + dumpDir + "/proinfo.bin"},
                     "سحب احتياطي للأقسام الحساسة إلى " + dumpDir);
        });

        QPushButton *btnDumpBoot = new QPushButton("🥾 سحب boot + vbmeta", w);
        btnDumpBoot->setProperty("class", "SecondaryBtn");
        connect(btnDumpBoot, &QPushButton::clicked, this, [this]() {
            QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
            QString dumpDir = LabRuntimeManager::instance().workspacesDir() + "/Dumps/MTK_Boot_" + ts;
            QDir().mkpath(dumpDir);
            runMtkOp({"r", "boot,vbmeta", dumpDir + "/boot.img," + dumpDir + "/vbmeta.img"},
                     "سحب boot و vbmeta إلى " + dumpDir);
        });

        r1->addWidget(btnGpt);
        r1->addWidget(btnBackupSec);
        r1->addWidget(btnDumpBoot);
        r1->addStretch();
        lay->addLayout(r1);

        // الصف الثاني: عمليات الصيانة والفك والواجهة الرسومية
        QHBoxLayout *r2 = new QHBoxLayout();
        QPushButton *btnFrp = new QPushButton("🔓 تخطي FRP (مسح قسم frp)", w);
        btnFrp->setProperty("class", "DangerBtn");
        connect(btnFrp, &QPushButton::clicked, this, [this]() {
            runMtkOp({"e", "frp"}, "مسح قسم الحماية FRP", true);
        });

        QPushButton *btnUnlockBl = new QPushButton("🗝️ فتح البوتلودر (seccfg unlock)", w);
        btnUnlockBl->setProperty("class", "DangerBtn");
        connect(btnUnlockBl, &QPushButton::clicked, this, [this]() {
            runMtkOp({"da", "seccfg", "unlock"}, "فتح البوتلودر عبر seccfg unlock", true);
        });

        QPushButton *btnFormat = new QPushButton("🧹 ضبط مصنع (metadata/userdata)", w);
        btnFormat->setProperty("class", "DangerBtn");
        connect(btnFormat, &QPushButton::clicked, this, [this]() {
            runMtkOp({"e", "metadata,userdata,md_udc"}, "مسح بيانات المستخدم وضبط المصنع", true);
        });

        QPushButton *btnGui = new QPushButton("🖥️ فتح واجهة mtk_gui الكاملة", w);
        btnGui->setProperty("class", "SecondaryBtn");
        connect(btnGui, &QPushButton::clicked, this, [this]() {
            auto &rm = LabRuntimeManager::instance();
            if (rm.mtkGuiScript().isEmpty()) {
                QMessageBox::warning(this, "ملف مفقود", "لم يتم العثور على mtk_gui.py");
                return;
            }
            QProcess::startDetached(rm.pythonExe(), {rm.mtkGuiScript()}, QFileInfo(rm.mtkGuiScript()).absolutePath());
            logMsg("تم تشغيل واجهة mtk_gui.py المستقلة.", "SUCCESS");
        });

        QPushButton *btnMount = new QPushButton("💽 تركيب الأقسام كقرص (WinFsp)", w);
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
                "لم يتم العثور على محرك bkerler/edl داخل Engines/edl/edl.py.\n"
                "يمكنك نسخ مستودع bkerler/edl داخل مجلد Engines/edl وسيعمل فوراً.");
            return;
        }
        if (askConfirm) {
            auto ans = QMessageBox::warning(this, "تأكيد عملية EDL حساسة",
                "هل أنت متأكد من تنفيذ عملية Qualcomm EDL التالية؟\n\n" + title,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }

        QStringList args;
        args << rm.edlScript();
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

        // محرك المطابقة الفورية مع loaders_index.json
        QGridLayout *matchGrid = new QGridLayout();
        edlHwidInput = new QLineEdit(w);
        edlHwidInput->setPlaceholderText("HW_ID (16 خانة، مثال: 000bf0e100000000)");
        edlPkHashInput = new QLineEdit(w);
        edlPkHashInput->setPlaceholderText("PK_HASH[:8] (أول 16 خانة، مثال: 60ba997fef6da9f0)");
        edlModelInput = new QLineEdit(w);
        edlModelInput->setPlaceholderText("أو كود الموديل (مثال: PD1818 / CPH...)");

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
                edlMatchInfoLbl->setText("⚠ لم يتم العثور على لودر مطابق في loaders_index.json — تأكد من فهرسة مجلد اللودرات.");
                edlMatchInfoLbl->setStyleSheet("color: #FCD34D; font-weight: bold;");
            }
        });

        matchGrid->addWidget(edlHwidInput, 0, 0);
        matchGrid->addWidget(edlPkHashInput, 0, 1);
        matchGrid->addWidget(edlModelInput, 0, 2);
        matchGrid->addWidget(matchLoaderBtn, 0, 3);
        lay->addLayout(matchGrid);

        edlMatchInfoLbl = new QLabel("ℹ️ أدخل HW_ID/PK_HASH أو الموديل للمطابقة الفورية، أو اتركه للوكيل الذكي ليقرأه تلقائياً عبر Sahara.", w);
        edlMatchInfoLbl->setStyleSheet("color: #A8C7FA; font-size: 12px;");
        lay->addWidget(edlMatchInfoLbl);

        // مسار اللودر الفعلي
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

        // أزرار عمليات EDL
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

        // سطر أوامر EDL حر
        QHBoxLayout *edlCmdRow = new QHBoxLayout();
        edlCustomCmdInput = new QLineEdit(w);
        edlCustomCmdInput->setPlaceholderText("أمر edl حر (مثال: r boot boot.img أو qfil rawprogram0.xml patch0.xml)...");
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
    // 3. تبويب استوديو الرومات (payload_dumper + abe.jar للنسخ المشفرة)
    // =========================================================================
    QWidget* createRomAndAbeTab() {
        QWidget *w = new QWidget(this);
        QVBoxLayout *lay = new QVBoxLayout(w);
        lay->setSpacing(10);

        // --- القسم أ: Payload Dumper ---
        QLabel *secA = new QLabel("1️⃣ استخراج ملفات النظام من payload.bin (يدعم Full OTA و Incremental OTA):", w);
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
        payloadPartsInput->setPlaceholderText("الأقسام المطلوبة (مثال: boot,init_boot,vbmeta — أو اتركه فارغاً لاستخراج الكل)");

        payloadOldDirInput = new QLineEdit(w);
        payloadOldDirInput->setPlaceholderText("مجلد old (اختياري للتحديثات التراكمية --diff فقط)...");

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

            QStringList args = {rm.payloadDumperScript(), "--out", outDir};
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

        // --- القسم ب: Android Backup Extractor (abe.jar) ---
        QLabel *secB = new QLabel("2️⃣ فك وحزم ملفات النسخ الاحتياطي (.ab) المشفرة بكلمة مرور عبر محرك Java (abe.jar):", w);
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

        QPushButton *btnAbeUnpack = new QPushButton("🔓 فك التشفير والتحويل إلى .tar (abe unpack)", w);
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
