#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QString>
#include <QWidget>

#include "backend/statusseverity.h"

class QMouseEvent;
class QTimer;

namespace traceview {

// Status messages as translucent cards over the dashboard's bottom-right
// corner. An overlay masked to its cards, so the canvas around them stays
// clickable. X dismisses a card; a click elsewhere on it opens the
// notification panel (cardClicked) and clears the cards. Up to kMaxCards,
// newest at the bottom, each fading in and out; a repeat of the newest
// card bumps its count instead of stacking.
//
// Everything is painted here, theme colours read at paint time, so a theme
// switch needs no extra wiring. MainWindow calls setArea() whenever the
// dashboard's area inside the parent moves or resizes.
class NotificationToasts : public QWidget {
    Q_OBJECT

public:
    explicit NotificationToasts(QWidget* parent);

    // `timeoutMs` <= 0 means the default. `source` (a device name, or empty)
    // is shown ahead of the text.
    void post(const QString& text, int timeoutMs, StatusSeverity severity,
              const QString& source = QString());
    // The parent-relative rectangle the cards may occupy; they stack up from
    // its bottom-right corner.
    void setArea(const QRect& area);

    int cardCount() const {
        return int(m_cards.size());
    }
    void clear();

signals:
    void cardClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    struct Card {
        QString text;
        QString source;
        StatusSeverity severity = StatusSeverity::Info;
        int repeats = 1;
        qint64 shownAtMs = 0;
        qint64 expiresAtMs = 0;
    };

    static constexpr int kMaxCards = 4;
    static constexpr int kDefaultTimeoutMs = 6000;
    static constexpr int kMinTimeoutMs = 2500;
    static constexpr int kFadeMs = 250;

    void tick();
    // Next frame while a card fades in or out, else when the next one starts
    // to: a card standing still repaints nothing, nor the charts under it.
    void scheduleTick();
    void relayout();
    int cardWidth() const;
    int cardHeight(const Card& card, int width) const;
    QString cardText(const Card& card) const;
    qreal opacityOf(const Card& card, qint64 nowMs) const;
    // Each card's rectangle, same order as m_cards (newest at the bottom).
    QVector<QRect> cardRects() const;
    static QRect closeRect(const QRect& card);

    QList<Card> m_cards;  // oldest first
    QRect m_area;
    QElapsedTimer m_clock;
    QTimer* m_timer = nullptr;
};

}  // namespace traceview
