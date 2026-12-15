#pragma once

#include <QWidget>

class QVBoxLayout;

namespace traceview {

class DockablePanelHeader;

// Base of the dockable panels: owns the header (DockablePanelHeader). A
// subclass fills bodyLayout() and gives preferredThickness(); where it sits
// is PanelDockController's business.
class DockablePanel : public QWidget {
    Q_OBJECT

public:
    explicit DockablePanel(QWidget* parent = nullptr);

    // The panel's fixed size along its docked axis: width when docked
    // left/right, height when docked top/bottom. Also used as the starting
    // size the first time the panel is floated. Panels don't otherwise
    // constrain their own size -- PanelDockController applies this via
    // setGeometry() rather than setFixedWidth()/setFixedHeight(), since a
    // fixed size on the "wrong" axis would break docking to the other pair
    // of edges.
    virtual int preferredThickness() const = 0;

    DockablePanelHeader* header() const {
        return m_header;
    }

protected:
    // Subclasses add their real content here instead of building their own
    // outer QVBoxLayout.
    QVBoxLayout* bodyLayout() const {
        return m_bodyLayout;
    }
    // The outer layout (header + bodyLayout()) -- exposed only so a subclass
    // that wants its content flush against the edges (LayersPanel) can zero
    // out its margins, matching each panel's pre-refactor look.
    QVBoxLayout* mainLayout() const {
        return m_mainLayout;
    }

private:
    DockablePanelHeader* m_header = nullptr;
    QVBoxLayout* m_mainLayout = nullptr;
    QVBoxLayout* m_bodyLayout = nullptr;
};

}  // namespace traceview
