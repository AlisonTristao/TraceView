#pragma once

#include <QTabBar>

namespace traceview {

// Flat tabs: the current one has a semibold label over an accent line, the
// others light up under the mouse. Paints itself entirely via QPainter (like ribbonicons.h) rather than
// through QStyle, so the shared stylesheet's QTabBar::tab rules don't apply
// here; colors are pulled straight from ThemeManager instead.
class RibbonTabBar : public QTabBar {
    Q_OBJECT

public:
    explicit RibbonTabBar(QWidget* parent = nullptr);

    // Marks a tab as carrying the small "x" drawn at its right end
    // (see paintEvent); clicking it emits tabCloseRequested
    // instead of selecting the tab. Off by default -- the fixed Run/Layout/
    // Devices tabs never call this.
    void setTabClosable(int index, bool closable);

signals:
    void tabCloseRequested(int index);

protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;

private:
    // Empty (isNull()) for a non-closable tab, or one not carrying the flag
    // set via setTabClosable().
    QRect closeButtonRect(int index) const;

    int m_hoverIndex = -1;
    int m_hoverCloseIndex = -1;
    bool m_keyboardFocus = false;
};

}  // namespace traceview
