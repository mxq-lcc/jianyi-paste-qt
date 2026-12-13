#pragma once

#include "managers/thememanager.h"
#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>

namespace jy::ui {

inline QLabel *label(const QString &text, const QString &style = {})
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(style);
    return l;
}

inline QPushButton *button(const QString &text, const QString &style = {}, const QString &icon = {})
{
    auto *b = new QPushButton(text);
    b->setObjectName(style);
    if (style == "primary") b->setProperty("primary", true);
    b->setCursor(Qt::PointingHandCursor);
    if (!icon.isEmpty()) b->setIcon(ThemeManager::icon(icon, style == "primary" ? QColor(Qt::white) : QColor()));
    return b;
}

inline QVBoxLayout *page(QWidget *widget)
{
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(26, 22, 26, 20);
    layout->setSpacing(16);
    return layout;
}

inline QHBoxLayout *heading(const QString &title, const QString &subtitle = {})
{
    auto *row = new QHBoxLayout;
    row->setSpacing(10);
    row->addWidget(label(title, "heading"));
    if (!subtitle.isEmpty()) row->addWidget(label(subtitle, "muted"));
    row->addStretch();
    return row;
}

inline QVBoxLayout *panel(QVBoxLayout *layout, const QString &title)
{
    auto *box = new QFrame;
    box->setObjectName("panel");
    auto *body = new QVBoxLayout(box);
    body->setContentsMargins(20, 16, 20, 18);
    body->setSpacing(12);
    if (!title.isEmpty()) body->addWidget(label(title, "section"));
    layout->addWidget(box);
    return body;
}

inline QVBoxLayout *scrollBody(QVBoxLayout *layout)
{
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *inside = new QWidget;
    auto *body = new QVBoxLayout(inside);
    body->setContentsMargins(0, 0, 6, 0);
    body->setSpacing(14);
    scroll->setWidget(inside);
    layout->addWidget(scroll, 1);
    return body;
}

} // namespace jy::ui
