#include "playlist.h"

#include <QSet>

namespace ambient {

double uniform(const Random &random, double low, double high)
{
    constexpr quint32 steps = 1u << 24;
    return low + (high - low) * (static_cast<double>(random(steps + 1)) / steps);
}

Playlist::Playlist(Random random, int historySize)
    : m_random(std::move(random)), m_historySize(historySize)
{
}

void Playlist::setItems(const QStringList &items)
{
    QStringList unique;
    QSet<QString> seen;
    for (const QString &item : items) {
        if (!item.isEmpty() && !seen.contains(item)) {
            seen.insert(item);
            unique.append(item);
        }
    }
    const QSet<QString> before(m_items.cbegin(), m_items.cend());
    m_items = unique;
    m_deck.removeIf([&seen](const QString &item) { return !seen.contains(item); });
    for (const QString &item : std::as_const(m_items)) {
        if (!before.contains(item)) {
            // A new item goes to a random place in what is left of the deck.
            const auto at
                = static_cast<qsizetype>(m_random(static_cast<quint32>(m_deck.size()) + 1));
            m_deck.insert(at, item);
        }
    }
}

int Playlist::recentWindow() const
{
    // Never so large that no item could be drawn.
    return static_cast<int>(qMin<qsizetype>(m_historySize, m_items.size() - 1));
}

void Playlist::refill()
{
    m_deck = m_items;
    for (qsizetype i = m_deck.size() - 1; i > 0; --i) {
        const auto j = static_cast<qsizetype>(m_random(static_cast<quint32>(i) + 1));
        m_deck.swapItemsAt(i, j);
    }
    // Items shown recently go to the back of the new deck, the most recent last.
    const QStringList recent = m_history.mid(qMax<qsizetype>(0, m_history.size() - recentWindow()));
    for (const QString &item : recent) {
        if (m_deck.removeOne(item))
            m_deck.append(item);
    }
}

QString Playlist::next()
{
    if (m_items.isEmpty())
        return { };
    if (m_deck.isEmpty())
        refill();
    const QString item = m_deck.takeFirst();
    m_history.append(item);
    while (m_history.size() > m_historySize)
        m_history.removeFirst();
    return item;
}

} // namespace ambient
