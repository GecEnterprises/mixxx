#pragma once

#include <QWidget>

namespace mixxx::tidaldecks {
class Adapter;
}

class QTextBrowser;

class WTidalDecks final : public QWidget {
  public:
    explicit WTidalDecks(mixxx::tidaldecks::Adapter* pAdapter,
            QWidget* pParent = nullptr);

  private:
    void refresh();

    mixxx::tidaldecks::Adapter* const m_pAdapter;
    QTextBrowser* const m_pDiagnostics;
};
