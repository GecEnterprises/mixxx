#include "widget/wtidaldecks.h"

#include <QTextBrowser>
#include <QVBoxLayout>

#include "controllers/tidaldecks/tidaldeckadapter.h"

namespace {

QString escaped(const QString& text) {
    return text.toHtmlEscaped();
}

QString deckSummary(int deckNumber, const mixxx::tidaldecks::DeckDiagnostics& diagnostics) {
    const QString request = diagnostics.requestId == 0
            ? QObject::tr("none")
            : QString::number(diagnostics.requestId);
    const QString loadCode = diagnostics.loadCode.isEmpty()
            ? QObject::tr("none")
            : escaped(diagnostics.loadCode);
    return QStringLiteral("<h3>%1</h3>"
                          "<table>"
                          "<tr><td><b>%2</b></td><td>%3</td></tr>"
                          "<tr><td><b>%4</b></td><td>%5</td></tr>"
                          "<tr><td><b>%6</b></td><td>%7</td></tr>"
                          "<tr><td><b>%8</b></td><td>%9</td></tr>"
                          "</table>")
            .arg(QObject::tr("Deck %1").arg(deckNumber),
                    QObject::tr("State"), escaped(diagnostics.state),
                    QObject::tr("Generation"), QString::number(diagnostics.generation),
                    QObject::tr("Request"), request,
                    QObject::tr("Load Code"), loadCode);
}

} // namespace

WTidalDecks::WTidalDecks(mixxx::tidaldecks::Adapter* pAdapter, QWidget* pParent)
        : QWidget(pParent),
          m_pAdapter(pAdapter),
          m_pDiagnostics(new QTextBrowser(this)) {
    auto* pLayout = new QVBoxLayout(this);
    pLayout->setContentsMargins(6, 6, 6, 6);
    m_pDiagnostics->setOpenExternalLinks(false);
    m_pDiagnostics->setReadOnly(true);
    pLayout->addWidget(m_pDiagnostics);

    if (m_pAdapter) {
        connect(m_pAdapter, &mixxx::tidaldecks::Adapter::diagnosticsChanged,
                this, &WTidalDecks::refresh);
    }
    refresh();
}

void WTidalDecks::refresh() {
    if (!m_pAdapter) {
        m_pDiagnostics->setHtml(QStringLiteral("<h2>%1</h2><p>%2</p>")
                .arg(tr("TidalDecks"), tr("Adapter unavailable.")));
        return;
    }

    QString html = QStringLiteral("<h2>%1</h2><p>%2</p><p><b>%3</b> %4</p>")
                           .arg(tr("TidalDecks"),
                                   tr("Adapter lifecycle diagnostics"),
                                   tr("Runtime status:"),
                                   tr("unavailable"));
    for (int deckNumber = 1; deckNumber <= 2; ++deckNumber) {
        const auto diagnostics = m_pAdapter->deckDiagnostics(deckNumber);
        html += deckSummary(deckNumber, diagnostics);
        if (!diagnostics.detail.isEmpty()) {
            html += QStringLiteral("<p>%1</p>").arg(escaped(diagnostics.detail));
        }
    }

    html += QStringLiteral("<h3>%1</h3><ul>").arg(tr("Recent commands"));
    const auto events = m_pAdapter->recentEvents();
    if (events.isEmpty()) {
        html += QStringLiteral("<li>%1</li>").arg(tr("No TidalDecks commands received."));
    } else {
        for (auto it = events.crbegin(); it != events.crend(); ++it) {
            const QString deck = it->deckNumber > 0
                    ? tr("Deck %1").arg(it->deckNumber)
                    : tr("System");
            const QString outcome = it->accepted ? tr("accepted") : tr("rejected");
            html += QStringLiteral("<li><b>%1</b> %2 · %3 · %4</li>")
                            .arg(escaped(it->timestamp.toString(Qt::ISODateWithMs)),
                                    escaped(deck), escaped(outcome),
                                    escaped(it->summary));
        }
    }
    html += QStringLiteral("</ul>");
    m_pDiagnostics->setHtml(html);
}
