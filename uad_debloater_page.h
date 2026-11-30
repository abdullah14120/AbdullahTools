#pragma once

#include "runtime_manager.h"

#include <QWidget>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QTextEdit>
#include <QMessageBox>
#include <QProcess>
#include <QFile>
#include <QColor>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QHash>
#include <QSet>
#include <QDateTime>
#include <functional>

struct UadPkgMeta {
    QString id;
    QString listCategory;   // Google, Oem, Aosp, Carrier, Misc
    QString removalLevel;   // Recommended, Advanced, Expert, Unsafe, Unlisted
    QString description;
};

class UadDebloaterPage : public QWidget {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    explicit UadDebloaterPage(LogCallback logger, QWidget *parent = nullptr)
        : QWidget(parent), m_logger(std::move(logger)) {
        buildUi();
        loadUadDatabase();
    }

private:
    LogCallback m_logger;
    QHash<QString, UadPkgMeta> m_db;

    struct DevicePkgRow {
        QString pkg;
        bool disabled = false;
        UadPkgMeta meta;
    };
    QList<DevicePkgRow> m_deviceRows;

    QLabel *m_banner = nullptr;
    QLineEdit *m_searchInput = nullptr;
    QComboBox *m_safetyFilter = nullptr;
    QComboBox *m_catFilter = nullptr;
    QTableWidget *m_table = nullptr;
    QTextEdit *m_descBox = nullptr;

    void logMsg(const QString &msg, const QString &level = "INFO") {
        if (m_logger) m_logger("[UAD-Debloater] " + msg, level);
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
        QLabel *title = new QLabel("🛡️ منظّف ومدير حزم النظام الاحترافي (UAD-NG Database + CLI)", card);
        title->setStyleSheet("font-size: 15px; font-weight: bold; color: #E3E3E3;");

        QPushButton *scanBtn = new QPushButton("📡 فحص حزم الهاتف المتصل الآن", card);
        scanBtn->setProperty("class", "ActionBtn");
        connect(scanBtn, &QPushButton::clicked, this, [this]() { scanConnectedDevicePackages(); });

        hdr->addWidget(title);
        hdr->addStretch();
        hdr->addWidget(scanBtn);
        layout->addLayout(hdr);

        m_banner = new QLabel("● جاري تحميل قاعدة بيانات UAD...", card);
        m_banner->setStyleSheet("background-color: #131314; color: #A8C7FA; border: 1px solid #282A2C; border-radius: 8px; padding: 7px 12px; font-weight: bold; font-size: 12px;");
        layout->addWidget(m_banner);

        // شريط البحث والفلترة
        QHBoxLayout *filterRow = new QHBoxLayout();
        m_searchInput = new QLineEdit(card);
        m_searchInput->setPlaceholderText("بحث باسم الحزمة أو الوصف (مثال: telemetry, facebook, miui, vivo)...");
        connect(m_searchInput, &QLineEdit::textChanged, this, [this]() { applyFilters(); });

        m_safetyFilter = new QComboBox(card);
        m_safetyFilter->addItems({"كل مستويات الأمان", "Recommended", "Advanced", "Expert", "Unsafe", "Unlisted"});
        connect(m_safetyFilter, &QComboBox::currentIndexChanged, this, [this]() { applyFilters(); });

        m_catFilter = new QComboBox(card);
        m_catFilter->addItems({"كل التصنيفات", "Oem", "Google", "Aosp", "Carrier", "Misc", "Unlisted"});
        connect(m_catFilter, &QComboBox::currentIndexChanged, this, [this]() { applyFilters(); });

        filterRow->addWidget(m_searchInput, 2);
        filterRow->addWidget(m_safetyFilter);
        filterRow->addWidget(m_catFilter);
        layout->addLayout(filterRow);

        // جدول الحزم
        m_table = new QTableWidget(card);
        m_table->setColumnCount(4);
        m_table->setHorizontalHeaderLabels({"اسم الحزمة (Package ID)", "التصنيف", "مستوى الأمان", "الحالة على الهاتف"});
        m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_table->verticalHeader()->setVisible(false);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_table->setStyleSheet(R"CSS(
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
                padding: 6px;
                border: none;
                border-bottom: 1px solid #333537;
                font-weight: bold;
            }
        )CSS");
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() { onRowSelected(); });
        layout->addWidget(m_table, 2);

        // مربع عرض الوصف التقني للحزمة المحددة
        m_descBox = new QTextEdit(card);
        m_descBox->setReadOnly(true);
        m_descBox->setMaximumHeight(82);
        m_descBox->setPlaceholderText("اضغط على أي حزمة في الجدول لعرض وصفها التقني الكامل وتحذيرات إزالتها...");
        m_descBox->setStyleSheet("background-color: #131314; color: #C4C7C5; border: 1px solid #282A2C; border-radius: 8px; padding: 6px; font-size: 12px;");
        layout->addWidget(m_descBox);

        // أزرار الإجراءات
        QHBoxLayout *actRow = new QHBoxLayout();
        QPushButton *uninstallBtn = new QPushButton("🗑️ إزالة المحدد (User 0)", card);
        uninstallBtn->setProperty("class", "DangerBtn");
        connect(uninstallBtn, &QPushButton::clicked, this, [this]() { executeOnSelected("uninstall"); });

        QPushButton *disableBtn = new QPushButton("⏸️ تعطيل المحدد (Disable)", card);
        disableBtn->setProperty("class", "SecondaryBtn");
        connect(disableBtn, &QPushButton::clicked, this, [this]() { executeOnSelected("disable"); });

        QPushButton *restoreBtn = new QPushButton("♻️ استعادة/تفعيل المحدد", card);
        restoreBtn->setProperty("class", "ActionBtn");
        connect(restoreBtn, &QPushButton::clicked, this, [this]() { executeOnSelected("restore"); });

        QPushButton *exportBtn = new QPushButton("💾 تصدير قائمة الحزم للنسخ الاحتياطي", card);
        exportBtn->setProperty("class", "SecondaryBtn");
        connect(exportBtn, &QPushButton::clicked, this, [this]() { exportCurrentPackagesBackup(); });

        actRow->addWidget(uninstallBtn);
        actRow->addWidget(disableBtn);
        actRow->addWidget(restoreBtn);
        actRow->addStretch();
        actRow->addWidget(exportBtn);
        layout->addLayout(actRow);

        outer->addWidget(card);
    }

    void loadUadDatabase() {
        m_db.clear();
        QString path = LabRuntimeManager::instance().uadListsJson();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            m_banner->setText("⚠ ملف DataFiles/uad_lists.json غير موجود بعد — ضعه لتفعيل التصنيف التلقائي للأمان.");
            return;
        }
        QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        if (!doc.isObject()) return;

        QJsonObject root = doc.object();
        for (auto it = root.begin(); it != root.end(); ++it) {
            QJsonObject obj = it.value().toObject();
            UadPkgMeta meta;
            meta.id = it.key();
            meta.listCategory = obj.value("list").toString("Misc");
            meta.removalLevel = obj.value("removal").toString("Unlisted");
            meta.description = obj.value("description").toString();
            m_db.insert(meta.id, meta);
        }

        m_banner->setText(QString("✔ تم تحميل قاعدة بيانات UAD بنجاح (%1 حزمة موثقة). اشبك الهاتف واضغط (فحص حزم الهاتف).").arg(m_db.size()));
    }

    void scanConnectedDevicePackages() {
        QString adb = LabRuntimeManager::instance().adbExe();
        QProcess pAll, pDis;
        pAll.start(adb, {"shell", "pm", "list", "packages"});
        if (!pAll.waitForFinished(8000)) {
            QMessageBox::warning(this, "خطأ اتصال", "تعذر قراءة الحزم عبر ADB! تأكد من توصيل الهاتف وتفعيل تصحيح الأخطاء.");
            return;
        }
        pDis.start(adb, {"shell", "pm", "list", "packages", "-d"});
        pDis.waitForFinished(5000);

        QSet<QString> disabledSet;
        for (const QString &l : QString::fromUtf8(pDis.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
            QString pkg = l.trimmed();
            if (pkg.startsWith("package:")) disabledSet.insert(pkg.mid(8).trimmed());
        }

        m_deviceRows.clear();
        for (const QString &l : QString::fromUtf8(pAll.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
            QString pkg = l.trimmed();
            if (!pkg.startsWith("package:")) continue;
            pkg = pkg.mid(8).trimmed();

            DevicePkgRow row;
            row.pkg = pkg;
            row.disabled = disabledSet.contains(pkg);
            if (m_db.contains(pkg)) {
                row.meta = m_db.value(pkg);
            } else {
                row.meta = {pkg, "Unlisted", "Unlisted", "حزمة غير مدرجة في قاعدة UAD (يُنصح بالحذر قبل إزالتها)."};
            }
            m_deviceRows.append(row);
        }

        applyFilters();
        m_banner->setText(QString("✔ تم فحص الهاتف بنجاح: %1 حزمة مثبتة (%2 معطّلة).").arg(m_deviceRows.size()).arg(disabledSet.size()));
        logMsg(QString("تم فحص %1 حزمة على الهاتف ومطابقتها مع قاعدة UAD.").arg(m_deviceRows.size()), "SUCCESS");
    }

    void applyFilters() {
        QString q = m_searchInput->text().trimmed().toLower();
        QString safety = m_safetyFilter->currentIndex() == 0 ? QString() : m_safetyFilter->currentText();
        QString cat = m_catFilter->currentIndex() == 0 ? QString() : m_catFilter->currentText();

        QList<const DevicePkgRow*> filtered;
        for (const auto &r : m_deviceRows) {
            if (!safety.isEmpty() && r.meta.removalLevel.compare(safety, Qt::CaseInsensitive) != 0) continue;
            if (!cat.isEmpty() && r.meta.listCategory.compare(cat, Qt::CaseInsensitive) != 0) continue;
            if (!q.isEmpty() && !r.pkg.toLower().contains(q) && !r.meta.description.toLower().contains(q)) continue;
            filtered.append(&r);
        }

        m_table->setRowCount(filtered.size());
        for (int i = 0; i < filtered.size(); ++i) {
            const auto *r = filtered[i];
            auto *pkgItem = new QTableWidgetItem(r->pkg);
            pkgItem->setData(Qt::UserRole, r->meta.description);
            m_table->setItem(i, 0, pkgItem);
            m_table->setItem(i, 1, new QTableWidgetItem(r->meta.listCategory));

            auto *lvlItem = new QTableWidgetItem(r->meta.removalLevel);
            if (r->meta.removalLevel == "Recommended") lvlItem->setForeground(QColor("#6DD58C"));
            else if (r->meta.removalLevel == "Advanced") lvlItem->setForeground(QColor("#A8C7FA"));
            else if (r->meta.removalLevel == "Expert") lvlItem->setForeground(QColor("#FCD34D"));
            else if (r->meta.removalLevel == "Unsafe") lvlItem->setForeground(QColor("#F2B8B5"));
            m_table->setItem(i, 2, lvlItem);

            auto *stItem = new QTableWidgetItem(r->disabled ? "معطّلة (Disabled)" : "نشطة (Enabled)");
            stItem->setForeground(r->disabled ? QColor("#FCD34D") : QColor("#E3E3E3"));
            m_table->setItem(i, 3, stItem);
        }
    }

    void onRowSelected() {
        auto items = m_table->selectedItems();
        if (items.isEmpty()) return;
        int row = items.first()->row();
        QString pkg = m_table->item(row, 0)->text();
        QString lvl = m_table->item(row, 2)->text();
        QString desc = m_table->item(row, 0)->data(Qt::UserRole).toString();
        m_descBox->setPlainText(QString("[%1 | الأمان: %2]\n%3").arg(pkg, lvl, desc));
    }

    void executeOnSelected(const QString &action) {
        QSet<int> rows;
        for (auto *it : m_table->selectedItems()) rows.insert(it->row());
        if (rows.isEmpty()) {
            QMessageBox::information(this, "تنبيه", "حدد حزمة واحدة أو أكثر من الجدول أولاً.");
            return;
        }

        QStringList pkgs;
        bool hasUnsafe = false;
        for (int r : rows) {
            pkgs << m_table->item(r, 0)->text();
            if (m_table->item(r, 2)->text() == "Unsafe") hasUnsafe = true;
        }

        if (hasUnsafe && action != "restore") {
            auto ans = QMessageBox::warning(this, "تحذير Bootloop!",
                "توجد حزمة مصنفة (Unsafe) ضمن اختيارك! إزالتها قد تسبب تعليق النظام (Bootloop).\nهل تريد المتابعة على مسؤوليتك؟",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }

        QString adb = LabRuntimeManager::instance().adbExe();
        int okCount = 0;
        for (const QString &pkg : pkgs) {
            QStringList args;
            if (action == "uninstall") args = {"shell", "pm", "uninstall", "-k", "--user", "0", pkg};
            else if (action == "disable") args = {"shell", "pm", "disable-user", "--user", "0", pkg};
            else if (action == "restore") args = {"shell", "cmd", "package", "install-existing", pkg};

            QProcess p;
            p.start(adb, args);
            p.waitForFinished(6000);
            QString out = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
            if (action == "restore") {
                QProcess pEn;
                pEn.start(adb, {"shell", "pm", "enable", pkg});
                pEn.waitForFinished(4000);
            }
            if (p.exitCode() == 0) okCount++;
            logMsg(QString("%1 [%2] -> %3").arg(action, pkg, out), p.exitCode() == 0 ? "SUCCESS" : "WARN");
        }

        m_banner->setText(QString("✔ تم تنفيذ (%1) على %2 من أصل %3 حزمة.").arg(action).arg(okCount).arg(pkgs.size()));
        scanConnectedDevicePackages();
    }

    void exportCurrentPackagesBackup() {
        QString ts = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
        QString outPath = LabRuntimeManager::instance().workspacesDir() + "/Backups/uad_packages_" + ts + ".txt";
        QFile f(outPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            for (const auto &r : m_deviceRows) {
                f.write((r.pkg + "\t" + r.meta.removalLevel + "\t" + (r.disabled ? "DISABLED" : "ENABLED") + "\n").toUtf8());
            }
            f.close();
            logMsg("✔ تم حفظ نسخة احتياطية لقائمة حزم الهاتف في: " + outPath, "SUCCESS");
            QMessageBox::information(this, "تم التصدير", "تم حفظ قائمة الحزم في:\n" + outPath);
        }
    }
};
