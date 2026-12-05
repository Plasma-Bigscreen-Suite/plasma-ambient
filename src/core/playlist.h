// The order items are shown in: a shuffled deck, refilled when it runs out, that never repeats an
// item it showed recently.
#pragma once

#include "random.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace ambient {

class Playlist {
public:
    // historySize: how many of the last items are remembered and kept out of the next draws.
    Playlist(Random random, int historySize = 50);

    // Replaces the items. Items no longer present leave the deck; new ones join it. History is
    // kept.
    void setItems(const QStringList &items);
    QStringList items() const { return m_items; }
    bool isEmpty() const { return m_items.isEmpty(); }

    // The next item, or an empty string when there are no items.
    QString next();

    // The last items shown, most recent last.
    QStringList history() const { return m_history; }

private:
    void refill();
    int recentWindow() const;

    Random m_random;
    int m_historySize;
    QStringList m_items;
    QStringList m_deck;
    QStringList m_history;
};

} // namespace ambient
