#include "managers/thememanager.h"
#include "core/configmanager.h"

#include <QApplication>
#include <QFile>
#include <QPainter>
#include <QPalette>
#include <QStyleHints>
#include <QSvgRenderer>

namespace jy {

ThemeManager::ThemeManager(ConfigManager *config) : m_config(config)
{
    qApp->setStyle("Fusion");
    connect(config, &ConfigManager::changed, this, &ThemeManager::apply);
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, &ThemeManager::apply);
    apply();
}

bool ThemeManager::dark()
{
    return qApp->palette().window().color().lightness() < 128;
}

void ThemeManager::apply()
{
    QString theme = m_config->get("theme").toString("light");
    if (theme == "auto") theme = qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark ? "dark" : "light";
    if (theme == m_theme) return;
    m_theme = theme;
    const bool night = theme == "dark";
    const QStringList keys{"canvas", "paper", "ink", "muted", "line", "tint", "accent", "primary", "hover", "faint", "danger"};
    const QStringList colors = night
        ? QStringList{"#121a24","#1c2633","#e8eff7","#a1b2c7","#334254","#163e40","#6cddc5","#107c71","#20988b","#243244","#ff8994"}
        : QStringList{"#f4f7fa","#ffffff","#14263c","#60738b","#dce4ed","#e0f3ef","#0b766c","#0b766c","#09655e","#ecf1f6","#b33748"};
    QPalette palette;
    palette.setColor(QPalette::Window, QColor(colors[0]));
    palette.setColor(QPalette::Base, QColor(colors[1]));
    palette.setColor(QPalette::Button, QColor(colors[1]));
    palette.setColor(QPalette::AlternateBase, QColor(colors[9]));
    for (const auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText, QPalette::ToolTipText})
        palette.setColor(role, QColor(colors[2]));
    palette.setColor(QPalette::PlaceholderText, QColor(colors[3]));
    palette.setColor(QPalette::ToolTipBase, QColor(colors[1]));
    palette.setColor(QPalette::Highlight, QColor(colors[7]));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    qApp->setPalette(palette);
    QFile file(":/themes/orbit.qss");
    if (file.open(QIODevice::ReadOnly)) {
        auto qss = QString::fromUtf8(file.readAll());
        for (int i = 0; i < keys.size(); ++i) qss.replace("@" + keys[i], colors[i]);
        qApp->setStyleSheet(qss);
    }
    emit changed();
}

QIcon ThemeManager::icon(const QString &name, const QColor &color)
{
    static const QHash<QString, QString> paths{
        {"library", "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z"},
        {"history", "M3 5v5h5 M3 10a9 9 0 1 1 1 7 M12 7v5l4 2"},
        {"preset", "M5 3h14v18l-7-4-7 4z M9 8h6 M9 12h4"},
        {"io", "M3 7h17l-4-4 M21 17H4l4 4"},
        {"settings", "M3 6h4m4 0h10M3 12h10m4 0h4M3 18h4m4 0h10 M7 4h4v4H7z M13 10h4v4h-4z M7 16h4v4H7z"},
        {"ai", "M10 3Q11 12 19 13Q11 14 10 22Q9 14 1 13Q9 12 10 3z M19 2v7 M15.5 5.5h7"},
        {"copy", "M9 8h11v13H9z M5 16H3V3h12v2"},
        {"plus", "M12 4v16M4 12h16"},
        {"edit", "M4 16L17 3l4 4L8 20l-5 1z M14 6l4 4"},
        {"search", "M17 10a7 7 0 1 1-14 0a7 7 0 1 1 14 0 M15 15l6 6"},
        {"trash", "M3 6h18M6 6l1 15h10l1-15M9 6V3h6v3M10 10v7m4-7v7"},
        {"menu", "M4 5h16M4 12h16M4 19h16"},
        {"folder", "M3 5h7l2 3h9v12H3z"}
    };
    const auto ink = color.isValid() ? color : QColor(dark() ? "#a1b2c7" : "#60738b");
    const auto svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
        "<path stroke='%1' stroke-width='1.75' stroke-linejoin='round' stroke-linecap='round' fill='none' d='%2'/></svg>")
        .arg(ink.name(), paths.value(name));
    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pix(48,48);
    pix.fill(Qt::transparent);
    QPainter painter(&pix);
    renderer.render(&painter);
    return QIcon(pix);
}

} // namespace jy
