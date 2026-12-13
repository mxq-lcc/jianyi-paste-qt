#pragma once

#include <QWidget>

namespace jy {
class OrbitManager;

class SettingsPage final : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(OrbitManager *manager);
};

} // namespace jy
