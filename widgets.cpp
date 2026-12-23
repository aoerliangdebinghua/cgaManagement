#include "widgets.h"

#include <QVariant>

CollapsibleSection::CollapsibleSection(const QString &title, QWidget *parent)
    : QWidget(parent)
{
    m_collapsed = false;

    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    QWidget *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("sectionBar"));
    m_header = new QHBoxLayout(bar);
    m_header->setContentsMargins(6, 2, 6, 2);
    m_header->setSpacing(6);

    m_toggle = new QToolButton(bar);
    m_toggle->setText(title);
    m_toggle->setCheckable(false);
    m_toggle->setAutoRaise(true);
    m_toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_toggle->setArrowType(Qt::DownArrow);
    m_toggle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_header->addWidget(m_toggle);
    m_header->addStretch(1);

    root->addWidget(bar);

    m_content = new QWidget(this);
    root->addWidget(m_content, 1);

    connect(m_toggle, &QToolButton::clicked, this, &CollapsibleSection::onToggle);

    bar->setStyleSheet(QStringLiteral(
        "QWidget#sectionBar { background:#eaeef3; border:1px solid #c8d0da;"
        " border-radius:3px; }"));
}

void CollapsibleSection::setTitle(const QString &t)
{
    m_toggle->setText(t);
}

void CollapsibleSection::setCollapsed(bool on)
{
    m_collapsed = on;
    m_content->setVisible(!on);
    m_toggle->setArrowType(on ? Qt::RightArrow : Qt::DownArrow);
}

void CollapsibleSection::onToggle()
{
    setCollapsed(!m_collapsed);
    emit collapsedChanged(m_collapsed);
}
