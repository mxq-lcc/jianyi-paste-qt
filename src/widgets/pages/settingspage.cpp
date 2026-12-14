#include "widgets/pages/settingspage.h"
#include "managers/orbitmanager.h"
#include "platform/autostart.h"
#include "widgets/ui.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QGridLayout>
#include <QKeySequenceEdit>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>

namespace jy {

SettingsPage::SettingsPage(OrbitManager *manager)
{
    auto *layout = ui::page(this);
    auto *title = ui::heading(tr("偏好设置"));
    auto *tutorial = ui::button(tr("使用指南"));
    title->addWidget(tutorial);
    layout->addLayout(title);
    auto *body = ui::scrollBody(layout);
    auto connectCheck = [manager](const QString &key, const QString &caption, bool fallback = true) {
        auto *box = new QCheckBox(caption);
        box->setObjectName(key);
        const auto sync = [manager, key, fallback, box] {
            const QSignalBlocker blocker(box);
            box->setChecked(manager->config.get(key).toBool(fallback));
        };
        sync();
        connect(&manager->config, &ConfigManager::changed, box, sync);
        connect(box, &QCheckBox::clicked, box, [manager, key, sync](bool checked) {
            if (!manager->update({{key, checked}})) sync();
        });
        return box;
    };
    auto spin = [manager](const QString &key, int min, int max, int fallback) {
        auto *control = new QSpinBox;
        control->setRange(min, max);
        control->setValue(manager->config.get(key).toInt(fallback));
        control->setKeyboardTracking(false);
        connect(control, &QSpinBox::valueChanged, control, [manager, key, control, fallback](int n) {
            if (!manager->update({{key, n}})) {
                QSignalBlocker block(control);
                control->setValue(manager->config.get(key).toInt(fallback));
            }
        });
        return control;
    };
    auto *general = ui::panel(body, tr("界面与启动"));
    auto *options = new QGridLayout;
    options->setHorizontalSpacing(14);
    options->setVerticalSpacing(12);
    auto *theme = new QComboBox;
    theme->setObjectName("theme");
    const QStringList themes{"light", "dark", "auto"};
    theme->addItems({tr("浅色"), tr("深色"), tr("跟随系统")});
    theme->setCurrentIndex(int(themes.indexOf(manager->config.get("theme").toString("light"))));
    connect(theme, &QComboBox::activated, this, [manager, themes, theme](int i) {
        if (!manager->update({{"theme", themes[i]}}))
            theme->setCurrentIndex(int(themes.indexOf(manager->config.get("theme").toString("light"))));
    });
    auto *lang = new QComboBox;
    lang->addItems({tr("简体中文"), "English"});
    lang->setCurrentIndex(manager->config.get("language") == "en" ? 1 : 0);
    connect(lang, &QComboBox::activated, this, [manager, lang](int i) {
        if (!manager->update({{"language", i ? "en" : "zh"}}))
            lang->setCurrentIndex(manager->config.get("language") == "en" ? 1 : 0);
    });
    options->addWidget(ui::label(tr("主题")), 0, 0);
    options->addWidget(theme, 0, 1);
    options->addWidget(ui::label(tr("语言（重启生效）")), 0, 2);
    options->addWidget(lang, 0, 3);
    options->addWidget(ui::label(tr("每行卡片数")), 1, 0);
    options->addWidget(spin("cardColumns", 2, 4, 3), 1, 1);
    options->addWidget(connectCheck("autopaste", tr("速贴后自动粘贴到原窗口")), 1, 2, 1, 2);
    auto *run = new QCheckBox(tr("登录 Windows 时启动"));
    run->setEnabled(AutoStart::isSupported());
    run->setChecked(AutoStart::isEnabled());
    if (AutoStart::needsRepair()) run->setText(tr("登录启动路径已变更，勾选修复"));
    connect(run, &QCheckBox::clicked, this, [manager, run](bool enabled) {
        if (!AutoStart::setEnabled(enabled)) {
            run->setChecked(!enabled);
            emit manager->failed(tr("无法更改开机启动设置。"));
        } else run->setText(tr("登录 Windows 时启动"));
    });
    options->addWidget(run, 2, 0, 1, 2);
    options->addWidget(connectCheck("minimized", tr("启动时收起管理窗口"), false), 2, 2, 1, 2);
    options->setColumnStretch(1, 1);
    options->setColumnStretch(3, 1);
    general->addLayout(options);

    auto *ball = ui::panel(body, tr("桌面悬浮球"));
    auto *ballRow = new QHBoxLayout;
    ballRow->setSpacing(14);
    ballRow->addWidget(connectCheck("showBall", tr("显示悬浮球")));
    auto *size = spin("ballSize", 32, 128, 56);
    size->setSuffix(" px");
    ballRow->addWidget(ui::label(tr("大小")));
    ballRow->addWidget(size, 1);
    auto *opacity = new QSpinBox;
    opacity->setRange(30, 100);
    opacity->setValue(qRound(manager->config.get("opacity").toDouble(0.92) * 100));
    opacity->setSuffix("%");
    opacity->setKeyboardTracking(false);
    connect(opacity, &QSpinBox::valueChanged, this, [manager, opacity](int n) {
        if (!manager->update({{"opacity", n / 100.0}})) {
            QSignalBlocker block(opacity);
            opacity->setValue(qRound(manager->config.get("opacity").toDouble(0.92) * 100));
        }
    });
    ballRow->addWidget(ui::label(tr("不透明度")));
    ballRow->addWidget(opacity, 1);
    ball->addLayout(ballRow);
    auto *skinRow = new QHBoxLayout;
    auto *skin = new QComboBox;
    skin->addItems({tr("青绿"), tr("深空"), tr("星环"), tr("落日"), tr("墨黑"), tr("自定义图片")});
    skin->setCurrentIndex(manager->config.get("skin").toInt());
    auto *browse = ui::button(tr("选择图片"));
    auto *reset = ui::button(tr("重置位置"));
    skinRow->addWidget(ui::label(tr("叶片配色")));
    skinRow->addWidget(skin, 1);
    skinRow->addWidget(browse);
    skinRow->addWidget(reset);
    ball->addLayout(skinRow);
    connect(browse, &QPushButton::clicked, this, [this, manager, skin] {
        const auto path = QFileDialog::getOpenFileName(this, tr("选择图标"), {}, tr("图片 (*.png *.jpg *.jpeg *.bmp *.webp)"));
        const auto data = path.isEmpty() ? QString{} :
            ClipboardService::encode(QImage(path).scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        if (!data.isEmpty()) manager->update({{"customIcon", data}, {"skin", 5}});
        else if (!path.isEmpty()) emit manager->failed(tr("图片无法读取。"));
        skin->setCurrentIndex(manager->config.get("skin").toInt());
    });
    connect(skin, &QComboBox::activated, this, [manager, browse, skin](int index) {
        if (index == 5 && manager->config.get("customIcon").toString().isEmpty()) browse->click();
        else if (!manager->update({{"skin", index}})) skin->setCurrentIndex(manager->config.get("skin").toInt());
    });
    connect(reset, &QPushButton::clicked, this, [manager] {
        if (manager->update({{"ballX", QJsonValue()}, {"ballY", QJsonValue()}, {"showBall", true}}))
            emit manager->resetBall();
    });

    auto *keys = ui::panel(body, tr("全局快捷键"));
    auto *keyRow = new QHBoxLayout;
    auto keyEditor = [manager](const QString &key, const QString &fallback) {
        auto *edit = new QKeySequenceEdit(QKeySequence(manager->config.get(key).toString(fallback)));
        edit->setMaximumSequenceLength(1);
        edit->setClearButtonEnabled(true);
        return edit;
    };
    auto *first = keyEditor("menuHotkey", "Alt+C");
    auto *second = keyEditor("historyHotkey", "Alt+V");
    auto *save = ui::button(tr("保存快捷键"), "primary");
    keyRow->addWidget(ui::label(tr("提示词库")));
    keyRow->addWidget(first, 1);
    keyRow->addWidget(ui::label(tr("复制记录")));
    keyRow->addWidget(second, 1);
    keyRow->addWidget(save);
    keys->addLayout(keyRow);
    auto *info = ui::label(tr("使用修饰键搭配字母、数字、空格或功能键。清空表示关闭。"), "muted");
    info->setWordWrap(true);
    keys->addWidget(info);
    connect(save, &QPushButton::clicked, this, [=] {
        const auto a = first->keySequence().toString(), b = second->keySequence().toString();
        if (!a.isEmpty() && a == b) {
            info->setText(tr("两个快捷键不能相同。"));
            return;
        }
        emit manager->hotkeysRequested(a, b);
    });
    connect(manager, &OrbitManager::hotkeyStatus, info, [=](const QString &message) {
        first->setKeySequence(QKeySequence(manager->config.get("menuHotkey").toString("Alt+C")));
        second->setKeySequence(QKeySequence(manager->config.get("historyHotkey").toString("Alt+V")));
        info->setText(message);
    });

    auto *record = ui::panel(body, tr("复制记录"));
    auto *types = new QHBoxLayout;
    types->addWidget(connectCheck("recordText", tr("文本")));
    types->addWidget(spin("textMax", 10, 2000, 500), 1);
    types->addWidget(connectCheck("recordImage", tr("图片")));
    types->addWidget(spin("imageMax", 1, 200, 30), 1);
    types->addWidget(connectCheck("recordFiles", tr("文件路径")));
    types->addWidget(spin("filesMax", 1, 500, 100), 1);
    record->addLayout(types);
    auto *note = ui::label(tr("分别设置保留条数。记录可能包含敏感内容，Windows 使用当前账户加密保存。关闭收录后，已有记录可在复制记录页清空。"), "muted");
    note->setWordWrap(true);
    record->addWidget(note);

    auto *limits = new QHBoxLayout;
    auto *capacity = new QSpinBox;
    auto *days = new QSpinBox;
    capacity->setObjectName("historyMiB");
    days->setObjectName("historyDays");
    capacity->setRange(0, 102400);
    days->setRange(0, 3650);
    capacity->setSuffix(" MiB");
    days->setSuffix(tr(" 天"));
    capacity->setSpecialValueText(tr("不限"));
    days->setSpecialValueText(tr("永久"));
    const auto syncLimits = [=] {
        capacity->setValue(manager->config.get("historyMiB").toInt());
        days->setValue(manager->config.get("historyDays").toInt());
    };
    syncLimits();
    limits->addWidget(ui::label(tr("内容容量")));
    limits->addWidget(capacity, 1);
    limits->addWidget(ui::label(tr("保留期限")));
    limits->addWidget(days, 1);
    auto *clean = ui::button(tr("保存并整理"));
    clean->setObjectName("applyHistoryLimits");
    limits->addWidget(clean);
    record->addLayout(limits);
    auto *usage = ui::label({}, "muted");
    usage->setWordWrap(true);
    const auto summarize = [=] {
        const auto &clips = manager->clipboard;
        usage->setText(tr("%1 条 · 内容约 %2 MiB（不含数据库开销）。置顶记录计入容量，始终保留。")
            .arg(clips.items().size()).arg(clips.usage() / 1048576.0, 0, 'f', 2));
    };
    connect(&manager->clipboard, &ClipboardService::changed, usage, summarize);
    summarize();
    record->addWidget(usage);
    connect(clean, &QPushButton::clicked, this, [=, this] {
        auto prefs = manager->config.settings();
        prefs["historyDays"] = days->value();
        prefs["historyMiB"] = capacity->value();
        const auto &items = manager->clipboard.items();
        const auto count = items.size() - ClipboardService::retained(items, prefs).size();
        if (QMessageBox::question(this, tr("整理复制记录"),
            tr("按当前限制将删除 %1 条未置顶记录，之后自动整理。此操作无法撤销，继续吗？").arg(count),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        if (!manager->update({{"historyDays", days->value()}, {"historyMiB", capacity->value()}})) {
            syncLimits();
            return;
        }
        QString error;
        if (!manager->clipboard.cleanup(error)) emit manager->failed(error);
        else summarize();
    });
    auto *release = ui::panel(body, tr("应用更新"));
    auto *versionRow = new QHBoxLayout;
    auto *version = ui::label(tr("当前版本 %1 · Qt").arg(QCoreApplication::applicationVersion()), "muted");
    auto *check = ui::button(tr("检查更新"));
    auto *link = ui::button(tr("查看发行页"));
    link->hide();
    versionRow->addWidget(version, 1);
    versionRow->addWidget(check);
    versionRow->addWidget(link);
    release->addLayout(versionRow);
    release->addWidget(connectCheck("autoCheck", tr("启动时在 GitHub 检查 Qt 发布包"), false));
    connect(link, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl("https://github.com/mxq-lcc/jianyi-paste-qt/releases"));
    });
    connect(check, &QPushButton::clicked, this, [manager, check, version] {
        check->setEnabled(false);
        version->setText(tr("正在检查…"));
        manager->exchange.checkRelease();
    });
    connect(&manager->exchange, &ExchangeService::releaseChecked, this,
            [check, version, link](const QString &text, bool available) {
        check->setEnabled(true);
        version->setText(text);
        link->setVisible(available);
    });
    if (manager->config.get("autoCheck").toBool()) QTimer::singleShot(1000, check, &QPushButton::click);
    body->addStretch();
    connect(tutorial, &QPushButton::clicked, manager, &OrbitManager::guideRequested);
}

} // namespace jy
