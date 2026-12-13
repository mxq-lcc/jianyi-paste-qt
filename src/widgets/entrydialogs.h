#pragma once

#include "core/entry.h"
#include <QDialog>

namespace jy {
class OrbitManager;

class EntryDialogs final : public QDialog {
    Q_OBJECT
public:
    using QDialog::QDialog;
    static bool edit(QWidget *owner, OrbitManager *manager, Entry entry = {});
    static bool copy(QWidget *owner, OrbitManager *manager, Entry entry, bool snippet);
    static void preview(QWidget *owner, const Entry &entry);
};

} // namespace jy
