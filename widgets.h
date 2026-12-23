#ifndef WIDGETS_H
#define WIDGETS_H

#include <QWidget>
#include <QToolButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>

// ------------------------------------------------------------------
// 可折叠分区：标题栏 + 内容区（点标题收/放）
// ------------------------------------------------------------------
class CollapsibleSection : public QWidget
{
    Q_OBJECT
public:
    explicit CollapsibleSection(const QString &title, QWidget *parent = 0);

    QWidget *content() const { return m_content; }
    QHBoxLayout *headerLayout() const { return m_header; }
    void setCollapsed(bool on);
    bool isCollapsed() const { return m_collapsed; }
    void setTitle(const QString &t);

signals:
    void collapsedChanged(bool collapsed);

private slots:
    void onToggle();

private:
    QToolButton *m_toggle;
    QWidget *m_content;
    QHBoxLayout *m_header;
    bool m_collapsed;
};

#endif // WIDGETS_H
