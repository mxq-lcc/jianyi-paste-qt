#include "widgets/entrydialogs.h"
#include "managers/orbitmanager.h"
#include "utils/template.h"
#include "widgets/ui.h"

#include <QComboBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QShortcut>

namespace jy {

bool EntryDialogs::edit(QWidget *owner, OrbitManager *manager, Entry entry)
{
    EntryDialogs dialog(owner);
    dialog.setWindowTitle(entry.id.isEmpty() ? tr("新增词条") : tr("编辑词条"));
    dialog.resize(570, 470);
    auto *layout = ui::page(&dialog);
    auto *name = new QLineEdit(entry.name);
    name->setObjectName("entryName");
    name->setPlaceholderText(tr("给这条内容起个名字"));
    auto *category = new QComboBox;
    category->setEditable(true);
    category->addItems(manager->categories());
    category->setEditText(Entry::normalizeCategory(entry.category));
    auto *form = new QFormLayout;
    form->addRow(tr("名称"), name);
    form->addRow(tr("分类"), category);
    layout->addLayout(form);
    auto *body = new QPlainTextEdit;
    body->setObjectName("entryContent");
    body->setPlainText(entry.content);
    body->setPlaceholderText(tr("输入正文，或添加图片后在这里写备注。\n用 {姓名} 这样的字段，复制时再填写。"));
    layout->addWidget(body, 1);
    auto *tokens = new QHBoxLayout;
    for (const auto &token : {tr("{日期}"), tr("{时间}"), tr("{日期时间}"), tr("{剪贴板}"), tr("{姓名}")}) {
        auto *insert = ui::button(token);
        connect(insert, &QPushButton::clicked, body, [body, token] { body->insertPlainText(token); body->setFocus(); });
        tokens->addWidget(insert);
    }
    layout->addLayout(tokens);
    auto *literal = new QCheckBox(tr("按原文复制（不展开模板字段）"));
    literal->setChecked(entry.literal);
    layout->addWidget(literal);
    auto *row = new QHBoxLayout;
    auto *file = ui::button(tr("添加图片"));
    auto *thumb = new QLabel;
    auto *remove = ui::button(tr("移除"), "quiet");
    auto *save = ui::button(tr("保存词条"), "primary");
    save->setObjectName("saveEntry");
    auto *cancel = ui::button(tr("取消"));
    row->addWidget(file);
    row->addWidget(thumb);
    row->addWidget(remove);
    row->addStretch();
    row->addWidget(cancel);
    row->addWidget(save);
    layout->addLayout(row);
    auto refresh = [&] {
        const auto image = ClipboardService::decode(entry.image);
        thumb->setPixmap(image.isNull() ? QPixmap{} : QPixmap::fromImage(image.scaled(54, 42, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        remove->setVisible(!entry.image.isEmpty());
        file->setText(entry.image.isEmpty() ? tr("添加图片") : tr("更换图片"));
    };
    refresh();
    connect(file, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getOpenFileName(&dialog, tr("选择图片"), {}, tr("图片 (*.png *.jpg *.jpeg *.bmp *.webp)"));
        if (path.isEmpty()) return;
        const QImage image(path);
        const auto data = ClipboardService::encode(image);
        if (data.isEmpty()) {
            QMessageBox::warning(&dialog, tr("未添加"), tr("图片无法读取。"));
            return;
        }
        entry.image = data;
        refresh();
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] { entry.image.clear(); refresh(); });
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dialog, [&] {
        entry.name = name->text();
        entry.category = category->currentText();
        entry.content = body->toPlainText();
        entry.literal = literal->isChecked();
        if (manager->save(entry)) dialog.accept();
    });
    save->setDefault(true);
    connect(new QShortcut(QKeySequence::Save, &dialog), &QShortcut::activated, save, &QPushButton::click);
    name->selectAll();
    name->setFocus();
    return dialog.exec() == Accepted;
}

bool EntryDialogs::copy(QWidget *owner, OrbitManager *manager, Entry entry, bool snippet)
{
    const auto fields = snippet && !entry.literal && entry.image.isEmpty() ? Template::fields(entry.content) : QStringList{};
    QHash<QString, QString> values;
    if (!fields.isEmpty()) {
        EntryDialogs dialog(owner);
        dialog.setWindowTitle(tr("填写模板字段"));
        dialog.resize(460, qMin(520, 160 + int(fields.size()) * 50));
        auto *layout = ui::page(&dialog);
        layout->addWidget(ui::label(entry.name, "section"));
        auto *form = new QFormLayout;
        ui::scrollBody(layout)->addLayout(form);
        QList<QLineEdit *> inputs;
        for (const auto &field : fields) {
            auto *edit = new QLineEdit;
            auto *title = ui::label(field.left(30));
            title->setMaximumWidth(155);
            title->setWordWrap(true);
            form->addRow(title, edit);
            inputs << edit;
        }
        auto *copyButton = ui::button(tr("填写并复制"), "primary");
        copyButton->setDefault(true);
        layout->addWidget(copyButton);
        connect(copyButton, &QPushButton::clicked, &dialog, &QDialog::accept);
        inputs.first()->setFocus();
        if (dialog.exec() != Accepted) return false;
        for (int i = 0; i < inputs.size(); ++i) values.insert(fields[i], inputs[i]->text());
    }
    return manager->copy(entry, values, snippet);
}

void EntryDialogs::preview(QWidget *owner, const Entry &entry)
{
    EntryDialogs dialog(owner);
    dialog.setWindowTitle(entry.name.isEmpty() ? tr("查看全文") : entry.name);
    dialog.resize(570, 410);
    auto *layout = ui::page(&dialog);
    if (!entry.image.isEmpty()) {
        auto *image = new QLabel;
        image->setAlignment(Qt::AlignCenter);
        image->setPixmap(QPixmap::fromImage(ClipboardService::decode(entry.image)).scaled(500, 260, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        layout->addWidget(image);
    }
    if (!entry.preview().isEmpty()) {
        auto *text = new QPlainTextEdit;
        text->setReadOnly(true);
        text->setPlainText(entry.preview());
        layout->addWidget(text, 1);
    }
    auto *done = ui::button(tr("关闭"));
    layout->addWidget(done, 0, Qt::AlignRight);
    connect(done, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

} // namespace jy
