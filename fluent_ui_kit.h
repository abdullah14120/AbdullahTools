#pragma once

#include "runtime_manager.h"

#include "ElaApplication.h"
#include "ElaDockWidget.h"
#include "ElaFlowLayout.h"
#include "ElaInteractiveCard.h"
#include "ElaMessageBar.h"
#include "ElaScrollPage.h"
#include "ElaScrollPageArea.h"
#include "ElaText.h"
#include "ElaTheme.h"
#include "ElaToolButton.h"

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
#include <QTextEdit>
#include <QTextCursor>
#include <QProgressBar>
#include <QFileDialog>
#include <QProcess>
#include <QPainter>
#include <QPixmap>
#include <QColor>
#include <QFont>
#include <QDir>
#include <QDateTime>
#include <QRegularExpression>
#include <functional>

// ============================================================================
// 1. محرك الثيم الموحّد (متجاوب تلقائياً مع ElaTheme Dark / Light)
// ============================================================================
class FluentThemeHelper {
public:
    static QString buildUnifiedStylesheet(ElaThemeType::ThemeMode mode) {
        const bool dark = (mode == ElaThemeType::Dark);
        const QString bgCard     = dark ? "#1E2024" : "#FFFFFF";
        const QString bgSurface  = dark ? "#16181C" : "#F5F7FA";
        const QString bgControl  = dark ? "#25282E" : "#EEF1F6";
        const QString bgHover    = dark ? "#2F343D" : "#E3E8F0";
        const QString border     = dark ? "#2E323A" : "#DCE1E8";
        const QString textMain   = dark ? "#EAECEF" : "#1C1E21";
        const QString textSub    = dark ? "#9BA3B0" : "#5B6472";
        const QString accent     = dark ? "#4CC2FF" : "#0067C0";
        const QString accentText = dark ? "#071E2E" : "#FFFFFF";
        const QString accentHov  = dark ? "#76D1FF" : "#1975C5";
        const QString dangerBg   = dark ? "#3E1F23" : "#FDECEC";
        const QString dangerFg   = dark ? "#FF9AA2" : "#B42318";
        const QString dangerBdr  = dark ? "#6E2B32" : "#F5C2C7";

        return QString(R"CSS(
            QFrame#Card {
                background-color: %1;
                border: 1px solid %5;
                border-radius: 12px;
            }
            QFrame#StatCard {
                background-color: %2;
                border: 1px solid %5;
                border-radius: 10px;
            }
            QLabel {
                color: %6;
                background: transparent;
            }
            QCheckBox {
                color: %6;
                spacing: 6px;
                font-size: 12px;
            }
            QLineEdit, QComboBox {
                background-color: %2;
                border: 1px solid %5;
                border-radius: 8px;
                padding: 7px 12px;
                color: %6;
                font-size: 13px;
                min-height: 20px;
            }
            QLineEdit:focus, QComboBox:focus {
                border: 1.5px solid %8;
            }
            QComboBox::drop-down { border: 0px; width: 22px; }
            QComboBox QAbstractItemView {
                background-color: %1;
                color: %6;
                border: 1px solid %5;
                selection-background-color: %8;
                selection-color: %9;
            }
            QPushButton.ActionBtn {
                background-color: %8;
                color: %9;
                border: none;
                border-radius: 8px;
                padding: 8px 16px;
                font-size: 12px;
                font-weight: bold;
            }
            QPushButton.ActionBtn:hover { background-color: %10; }
            QPushButton.ActionBtn:disabled { background-color: %3; color: %7; }
            QPushButton.SecondaryBtn {
                background-color: %3;
                color: %6;
                border: 1px solid %5;
                border-radius: 8px;
                padding: 7px 14px;
                font-size: 12px;
                font-weight: 600;
            }
            QPushButton.SecondaryBtn:hover {
                background-color: %4;
                border: 1px solid %8;
            }
            QPushButton.DangerBtn {
                background-color: %11;
                color: %12;
                border: 1px solid %13;
                border-radius: 8px;
                padding: 7px 14px;
                font-size: 12px;
                font-weight: bold;
            }
            QPushButton.DangerBtn:hover {
                background-color: %13;
                color: #FFFFFF;
            }
            QProgressBar {
                background-color: %3;
                border: 1px solid %5;
                border-radius: 6px;
                text-align: center;
                color: %6;
                font-weight: bold;
                font-size: 11px;
            }
            QProgressBar::chunk {
                background-color: %8;
                border-radius: 5px;
            }
            QTableWidget {
                background-color: %2;
                color: %6;
                border: 1px solid %5;
                border-radius: 10px;
                gridline-color: %5;
                selection-background-color: %3;
                selection-color: %8;
                font-size: 12px;
            }
            QHeaderView::section {
                background-color: %1;
                color: %7;
                padding: 8px;
                border: none;
                border-bottom: 1px solid %5;
                font-weight: bold;
                font-size: 12px;
            }
            QTabWidget::pane {
                border: 1px solid %5;
                border-radius: 10px;
                background-color: %2;
                padding: 8px;
            }
            QTabBar::tab {
                background-color: %3;
                color: %7;
                padding: 8px 16px;
                margin-left: 4px;
                border-top-left-radius: 8px;
                border-top-right-radius: 8px;
                font-weight: 600;
            }
            QTabBar::tab:selected {
                background-color: %8;
                color: %9;
            }
        )CSS").arg(bgCard, bgSurface, bgControl, bgHover, border, textMain, textSub,
                   accent, accentText, accentHov, dangerBg, dangerFg, dangerBdr);
    }

    // توليد أيقونة بطاقة متجهة عالية الدقة برمجياً بدون الحاجة لملفات صور خارجية
    static QPixmap makeBadgePixmap(const QString &glyph, const QColor &bgStart, const QColor &bgEnd) {
        QPixmap pm(96, 96);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);

        QLinearGradient grad(0, 0, 96, 96);
        grad.setColorAt(0.0, bgStart);
        grad.setColorAt(1.0, bgEnd);
        p.setBrush(grad);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(4, 4, 88, 88, 22, 22);

        p.setPen(Qt::white);
        QFont f("Segoe UI", 26, QFont::Bold);
        p.setFont(f);
        p.drawText(pm.rect(), Qt::AlignCenter, glyph);
        return pm;
    }
};

// ============================================================================
// 2. غلاف الصفحات الموحّد (مستوحى من T_BasePage في ElaWidgetTools V3.0)
//    يمنح كل صفحات الأداة عنواناً نظيفاً + تمرير شاشة سلس + RTL متناسق
// ============================================================================
class LabFluentPage : public ElaScrollPage {
public:
    LabFluentPage(const QString &pageTitle,
                  const QString &pageDescription,
                  QWidget *innerWidget,
                  bool scrollable = true,
                  QWidget *parent = nullptr)
        : ElaScrollPage(parent) {
        setWindowTitle(pageTitle);
        setTitleVisible(false);
        setContentsMargins(22, 10, 18, 0);

        // الرأس الموحّد للصفحة (العنوان + الوصف + زر تبديل الثيم السريع)
        QWidget *headerWidget = new QWidget(this);
        headerWidget->setLayoutDirection(Qt::RightToLeft);

        ElaText *titleText = new ElaText(pageTitle, headerWidget);
        titleText->setTextPixelSize(eApp->getFontPixelSize() + 10);
        titleText->setIsBold(true);

        ElaText *descText = new ElaText(pageDescription, headerWidget);
        descText->setTextPixelSize(eApp->getFontPixelSize() - 1);

        ElaToolButton *themeBtn = new ElaToolButton(headerWidget);
        themeBtn->setFixedSize(34, 34);
        themeBtn->setIsTransparent(false);
        themeBtn->setElaIcon(ElaIconType::MoonStars);
        themeBtn->setToolTip("تبديل المظهر (داكن / فاتح)");
        connect(themeBtn, &ElaToolButton::clicked, this, []() {
            eTheme->setThemeMode(eTheme->getThemeMode() == ElaThemeType::Dark
                                     ? ElaThemeType::Light
                                     : ElaThemeType::Dark);
        });

        QHBoxLayout *topRow = new QHBoxLayout();
        topRow->setContentsMargins(0, 0, 0, 0);
        topRow->addWidget(titleText, 1);
        topRow->addWidget(themeBtn);

        QVBoxLayout *hdrLay = new QVBoxLayout(headerWidget);
        hdrLay->setContentsMargins(0, 0, 0, 12);
        hdrLay->setSpacing(4);
        hdrLay->addLayout(topRow);
        hdrLay->addWidget(descText);
        setTopCustomWidget(headerWidget);

        // تغليف المحتوى الداخلي بـ RTL وتطبيق ثيم موحد
        QWidget *wrapper = new QWidget(this);
        wrapper->setLayoutDirection(Qt::RightToLeft);
        wrapper->setWindowTitle(pageTitle);
        wrapper->setStyleSheet("background-color: transparent;");
        QVBoxLayout *wrapLay = new QVBoxLayout(wrapper);
        wrapLay->setContentsMargins(0, 0, 4, 18);
        wrapLay->setSpacing(0);
        innerWidget->setParent(wrapper);
        innerWidget->setLayoutDirection(Qt::RightToLeft);
        wrapLay->addWidget(innerWidget);

        addCentralWidget(wrapper, scrollable, false, 0);
    }
};

// ============================================================================
// 3. الصفحة الرئيسية الجديدة بتصميم Escrcpy + ElaInteractiveCard
// ============================================================================
class EscrcpyHomePage : public ElaScrollPage {
public:
    struct Callbacks {
        std::function<void(const QString&, const QString&)> log;
        std::function<void(const QString&)> navigateTo;
        std::function<void()> launchScrcpy;
        std::function<void(const QStringList&, const QString&)> runAdb;
        std::function<void()> restartAdbServer;
    };

    explicit EscrcpyHomePage(Callbacks cb, QWidget *parent = nullptr)
        : ElaScrollPage(parent), m_cb(std::move(cb)) {
        setWindowTitle("لوحة الأجهزة");
        setTitleVisible(false);
        setContentsMargins(22, 10, 18, 0);
        buildUi();
        refreshDevicesTable();
    }

    void refreshDevicesTable() {
        QString adb = LabRuntimeManager::instance().adbExe();
        QProcess *p = new QProcess(this);
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this, p](int, QProcess::ExitStatus) {
            QString raw = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
            p->deleteLater();
            populateDevicesFromAdb(raw);
        });
        p->start(adb, {"devices", "-l"});
    }

private:
    Callbacks m_cb;
    QTableWidget *m_deviceTable = nullptr;
    QLabel *m_summaryLbl = nullptr;
    QLineEdit *m_quickIpInput = nullptr;

    void buildUi() {
        // الرأس العلوي
        QWidget *headerWidget = new QWidget(this);
        headerWidget->setLayoutDirection(Qt::RightToLeft);
        QHBoxLayout *hdrRow = new QHBoxLayout(headerWidget);
        hdrRow->setContentsMargins(0, 0, 0, 12);

        QVBoxLayout *titleCol = new QVBoxLayout();
        titleCol->setSpacing(3);
        ElaText *title = new ElaText("مركز الأجهزة والتحكم السريع", headerWidget);
        title->setTextPixelSize(eApp->getFontPixelSize() + 11);
        title->setIsBold(true);
        ElaText *sub = new ElaText("إدارة فورية للأجهزة المتصلة عبر USB والواي فاي والوصول السريع لمختبرات الصيانة", headerWidget);
        sub->setTextPixelSize(eApp->getFontPixelSize() - 1);
        titleCol->addWidget(title);
        titleCol->addWidget(sub);

        ElaToolButton *refreshBtn = new ElaToolButton(headerWidget);
        refreshBtn->setText("تحديث الأجهزة");
        refreshBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        refreshBtn->setElaIcon(ElaIconType::ArrowRotateRight);
        refreshBtn->setIsTransparent(false);
        connect(refreshBtn, &ElaToolButton::clicked, this, [this]() { refreshDevicesTable(); });

        ElaToolButton *themeBtn = new ElaToolButton(headerWidget);
        themeBtn->setFixedSize(34, 34);
        themeBtn->setIsTransparent(false);
        themeBtn->setElaIcon(ElaIconType::MoonStars);
        themeBtn->setToolTip("تبديل المظهر (داكن / فاتح)");
        connect(themeBtn, &ElaToolButton::clicked, this, []() {
            eTheme->setThemeMode(eTheme->getThemeMode() == ElaThemeType::Dark
                                     ? ElaThemeType::Light
                                     : ElaThemeType::Dark);
        });

        hdrRow->addLayout(titleCol, 1);
        hdrRow->addWidget(refreshBtn);
        hdrRow->addWidget(themeBtn);
        setTopCustomWidget(headerWidget);

        // جسم الصفحة
        QWidget *body = new QWidget(this);
        body->setLayoutDirection(Qt::RightToLeft);
        body->setWindowTitle("لوحة الأجهزة");
        body->setStyleSheet("background-color: transparent;");
        QVBoxLayout *mainLay = new QVBoxLayout(body);
        mainLay->setContentsMargins(0, 0, 4, 24);
        mainLay->setSpacing(18);

        // --- القسم 1: جدول الأجهزة الحية بنمط Escrcpy ---
        ElaScrollPageArea *tableCard = new ElaScrollPageArea(body);
        tableCard->setBorderRadius(10);
        tableCard->setMinimumHeight(250);
        tableCard->setMaximumHeight(QWIDGETSIZE_MAX);
        QVBoxLayout *tblLay = new QVBoxLayout(tableCard);
        tblLay->setContentsMargins(16, 14, 16, 14);
        tblLay->setSpacing(10);

        QHBoxLayout *tblTop = new QHBoxLayout();
        m_summaryLbl = new QLabel("● جاري فحص الأجهزة المتصلة...", tableCard);
        m_summaryLbl->setStyleSheet("font-weight: bold; font-size: 13px;");
        tblTop->addWidget(m_summaryLbl);
        tblTop->addStretch();
        tblLay->addLayout(tblTop);

        m_deviceTable = new QTableWidget(tableCard);
        m_deviceTable->setColumnCount(4);
        m_deviceTable->setHorizontalHeaderLabels({"الرقم التسلسلي / العنوان", "الموديل / الاسم", "الحالة", "أدوات التحكم الفوري"});
        m_deviceTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_deviceTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_deviceTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_deviceTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_deviceTable->verticalHeader()->setVisible(false);
        m_deviceTable->verticalHeader()->setDefaultSectionSize(44);
        m_deviceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_deviceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_deviceTable->setMinimumHeight(140);
        tblLay->addWidget(m_deviceTable);

        // شريط الربط اللاسلكي السريع السفلي (مطابق لشريط Escrcpy السفلي)
        QHBoxLayout *connBar = new QHBoxLayout();
        connBar->setSpacing(8);
        m_quickIpInput = new QLineEdit(tableCard);
        m_quickIpInput->setPlaceholderText("عنوان الواي فاي السريع (مثال: 192.168.1.15:5555)...");

        QPushButton *btnConnect = new QPushButton("اتصال لاسلكي", tableCard);
        btnConnect->setProperty("class", "ActionBtn");
        connect(btnConnect, &QPushButton::clicked, this, [this]() {
            QString addr = m_quickIpInput->text().trimmed();
            if (addr.isEmpty()) return;
            if (m_cb.runAdb) m_cb.runAdb({"connect", addr}, "تم إرسال طلب الربط اللاسلكي إلى " + addr);
            ElaMessageBar::success(ElaMessageBarType::BottomRight, "الربط اللاسلكي", "جاري الاتصال بـ " + addr, 2200);
        });

        QPushButton *btnTcpip = new QPushButton("تفعيل منفذ 5555", tableCard);
        btnTcpip->setProperty("class", "SecondaryBtn");
        connect(btnTcpip, &QPushButton::clicked, this, [this]() {
            if (m_cb.runAdb) m_cb.runAdb({"tcpip", "5555"}, "تم تفعيل ADB Wi-Fi على المنفذ 5555");
        });

        QPushButton *btnRestartAdb = new QPushButton("إعادة تشغيل ADB", tableCard);
        btnRestartAdb->setProperty("class", "SecondaryBtn");
        connect(btnRestartAdb, &QPushButton::clicked, this, [this]() {
            if (m_cb.restartAdbServer) m_cb.restartAdbServer();
        });

        connBar->addWidget(m_quickIpInput, 1);
        connBar->addWidget(btnConnect);
        connBar->addWidget(btnTcpip);
        connBar->addWidget(btnRestartAdb);
        tblLay->addLayout(connBar);
        mainLay->addWidget(tableCard);

        // --- القسم 2: بطاقات الوصول السريع للمختبرات المتقدمة (ElaFlowLayout) ---
        ElaText *secTitle = new ElaText("الوصول السريع إلى مختبرات الصيانة", body);
        secTitle->setTextPixelSize(eApp->getFontPixelSize() + 4);
        secTitle->setIsBold(true);
        mainLay->addWidget(secTitle);

        ElaFlowLayout *flow = new ElaFlowLayout(0, 14, 14);
        flow->setIsAnimation(true);

        auto addQuickCard = [&](const QString &glyph, const QColor &c1, const QColor &c2,
                                const QString &cardTitle, const QString &cardSub, const QString &routeKey) {
            ElaInteractiveCard *card = new ElaInteractiveCard(body);
            card->setFixedSize(265, 86);
            card->setCardPixmap(FluentThemeHelper::makeBadgePixmap(glyph, c1, c2));
            card->setTitle(cardTitle);
            card->setSubTitle(cardSub);
            connect(card, &ElaInteractiveCard::clicked, this, [this, routeKey]() {
                if (m_cb.navigateTo) m_cb.navigateTo(routeKey);
            });
            flow->addWidget(card);
        };

        addQuickCard("AI",  QColor("#2563EB"), QColor("#06B6D4"), "مهندس الصيانة الذكي",  "تشخيص وإصلاح بـ 14 أداة + Vision", "ai");
        addQuickCard("MTK", QColor("#D97706"), QColor("#EF4444"), "مختبر المعالجات والروم", "BROM / EDL 9008 / Payload / ABE",  "mtk");
        addQuickCard("WA",  QColor("#059669"), QColor("#10B981"), "مركز الواتساب الشامل",  "نقل كامل + جلسات + عارض أوفلاين",   "wa");
        addQuickCard("UAD", QColor("#7C3AED"), QColor("#A855F7"), "منظّف حزم النظام UAD",  "فحص وتنظيف التطبيقات بأمان",       "uad");
        addQuickCard("PLG", QColor("#0891B2"), QColor("#3B82F6"), "الإضافات الديناميكية",  "سكربتات .py / .zip ومكتبات pip",    "plugins");
        addQuickCard("LAB", QColor("#475569"), QColor("#64748B"), "مركز البيئات والمحركات", "Python / JRE / اللودرات / UsbDk",  "runtime");

        mainLay->addLayout(flow);
        mainLay->addStretch();
        addCentralWidget(body, true, false, 0);
    }

    void populateDevicesFromAdb(const QString &raw) {
        struct DevRow { QString serial; QString model; QString state; };
        QList<DevRow> rows;

        QStringList lines = raw.split('\n', Qt::SkipEmptyParts);
        for (int i = 1; i < lines.size(); ++i) {
            QString l = lines[i].trimmed();
            if (l.isEmpty()) continue;
            QStringList parts = l.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
            if (parts.size() < 2) continue;

            DevRow r;
            r.serial = parts[0];
            r.state = parts[1];
            r.model = "Android Device";
            for (const QString &tok : parts) {
                if (tok.startsWith("model:")) {
                    r.model = tok.mid(6).replace('_', ' ');
                    break;
                }
            }
            rows.append(r);
        }

        m_deviceTable->setRowCount(rows.size());
        if (rows.isEmpty()) {
            m_summaryLbl->setText("● لا توجد أجهزة ADB متصلة حالياً — وصّل الهاتف بـ USB أو عبر الواي فاي بالأسفل (أجهزة BROM/EDL تُرصد في مختبر المعالجات والوكيل الذكي).");
            return;
        }

        m_summaryLbl->setText(QString("● تم رصد %1 جهاز متصل وجاهز للتحكم المباشر").arg(rows.size()));

        for (int i = 0; i < rows.size(); ++i) {
            const auto &r = rows[i];
            m_deviceTable->setItem(i, 0, new QTableWidgetItem(r.serial));
            m_deviceTable->setItem(i, 1, new QTableWidgetItem(r.model));

            QString stArabic = (r.state == "device") ? "متصل ✔"
                             : (r.state == "unauthorized") ? "بانتظار الموافقة"
                             : (r.state == "offline") ? "غير مستجيب" : r.state;
            auto *stItem = new QTableWidgetItem(stArabic);
            stItem->setForeground(r.state == "device" ? QColor("#34D399") : QColor("#FBBF24"));
            m_deviceTable->setItem(i, 2, stItem);

            // أزرار التحكم الفوري داخل صف الجهاز (مثل Escrcpy)
            QWidget *actCell = new QWidget(m_deviceTable);
            QHBoxLayout *actLay = new QHBoxLayout(actCell);
            actLay->setContentsMargins(6, 4, 6, 4);
            actLay->setSpacing(6);

            QPushButton *bMirror = new QPushButton("عرض الشاشة", actCell);
            bMirror->setProperty("class", "ActionBtn");
            connect(bMirror, &QPushButton::clicked, this, [this]() {
                if (m_cb.launchScrcpy) m_cb.launchScrcpy();
            });

            QPushButton *bApk = new QPushButton("تثبيت APK", actCell);
            bApk->setProperty("class", "SecondaryBtn");
            connect(bApk, &QPushButton::clicked, this, [this, serial = r.serial]() {
                QString apk = QFileDialog::getOpenFileName(this, "اختر ملف APK للتثبيت", "", "Android Package (*.apk)");
                if (!apk.isEmpty() && m_cb.runAdb) {
                    m_cb.runAdb({"-s", serial, "install", "-r", "-g", apk}, "تم تثبيت التطبيق على " + serial);
                }
            });

            QPushButton *bShot = new QPushButton("لقطة شاشة", actCell);
            bShot->setProperty("class", "SecondaryBtn");
            connect(bShot, &QPushButton::clicked, this, [this, serial = r.serial]() {
                QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
                QString out = LabRuntimeManager::instance().workspacesDir() + "/screen_" + ts + ".png";
                if (m_cb.runAdb) {
                    m_cb.runAdb({"-s", serial, "exec-out", "screencap", "-p"}, "التقاط الشاشة — استخدم تبويب اللاسلكي لحفظ الصورة في المسار المحدد.");
                }
                Q_UNUSED(out);
            });

            QPushButton *bReboot = new QPushButton("إعادة تشغيل", actCell);
            bReboot->setProperty("class", "SecondaryBtn");
            connect(bReboot, &QPushButton::clicked, this, [this, serial = r.serial]() {
                if (m_cb.runAdb) m_cb.runAdb({"-s", serial, "reboot"}, "تم إرسال أمر إعادة التشغيل إلى " + serial);
            });

            actLay->addWidget(bMirror);
            actLay->addWidget(bApk);
            actLay->addWidget(bShot);
            actLay->addWidget(bReboot);
            actLay->addStretch();
            m_deviceTable->setCellWidget(i, 3, actCell);
        }
    }
};

// ============================================================================
// 4. لوحة سجل العمليات القابلة للطي والإرساء (ElaDockWidget)
// ============================================================================
class FluentLogPanel : public QWidget {
public:
    explicit FluentLogPanel(QWidget *parent = nullptr) : QWidget(parent) {
        setLayoutDirection(Qt::RightToLeft);
        QVBoxLayout *lay = new QVBoxLayout(this);
        lay->setContentsMargins(10, 6, 10, 8);
        lay->setSpacing(6);

        QHBoxLayout *topRow = new QHBoxLayout();
        QLabel *lbl = new QLabel("سجل العمليات والمخرجات المباشر", this);
        lbl->setStyleSheet("font-weight: bold; font-size: 12px;");

        progressBar = new QProgressBar(this);
        progressBar->setFixedSize(160, 10);
        progressBar->setRange(0, 100);
        progressBar->setValue(100);
        progressBar->setTextVisible(false);

        QPushButton *clearBtn = new QPushButton("مسح السجل", this);
        clearBtn->setProperty("class", "SecondaryBtn");
        connect(clearBtn, &QPushButton::clicked, this, [this]() { console->clear(); });

        topRow->addWidget(lbl);
        topRow->addStretch();
        topRow->addWidget(progressBar);
        topRow->addWidget(clearBtn);
        lay->addLayout(topRow);

        console = new QTextEdit(this);
        console->setReadOnly(true);
        console->setLayoutDirection(Qt::LeftToRight);
        console->document()->setDocumentMargin(8);
        console->document()->setMaximumBlockCount(2000);
        console->setStyleSheet(
            "QTextEdit { background-color: #111317; color: #E3E7EE; border: 1px solid #2A2E37; "
            "border-radius: 8px; font-family: 'Consolas', 'IBM Plex Sans Arabic', monospace; font-size: 12px; }");
        lay->addWidget(console, 1);
    }

    QTextEdit *console = nullptr;
    QProgressBar *progressBar = nullptr;
};
