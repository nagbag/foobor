#include "lyricswidget.h"

#include <QScrollBar>
#include <QPropertyAnimation>

// ---------------------------------------------------------------------------
// Shared style constants
// ---------------------------------------------------------------------------
static const char *kStyleBase =
    "QLabel { color: rgba(255,255,255,0.45); background: transparent; "
    "         font-size: 14px; padding: 4px 12px; }";

static const char *kStyleActive =
    "QLabel { color: rgba(255,255,255,1.0); background: transparent; "
    "         font-size: 15px; font-weight: bold; padding: 4px 12px; }";

static const char *kStyleNone =
    "QLabel { color: rgba(255,255,255,0.25); background: transparent; "
    "         font-size: 14px; padding: 4px 12px; }";

// ---------------------------------------------------------------------------
LyricsWidget::LyricsWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ── Scroll area ──────────────────────────────────────────────────────────
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroll->setStyleSheet("background: transparent;");
    m_scroll->viewport()->setStyleSheet("background: transparent;");

    m_container = new QWidget;
    m_container->setStyleSheet("background: transparent;");
    m_layout = new QVBoxLayout(m_container);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(2);
    m_scroll->setWidget(m_container);
    root->addWidget(m_scroll, 1);

    // ── No-lyrics label (shown instead of scroll area) ───────────────────────
    m_noLyricsLabel = new QLabel("No Lyrics Found", this);
    m_noLyricsLabel->setAlignment(Qt::AlignCenter);
    m_noLyricsLabel->setStyleSheet(
        "QLabel { color: rgba(255,255,255,0.3); font-size: 15px; "
        "         background: transparent; }");
    root->addWidget(m_noLyricsLabel);

    showNoLyrics(); // default state
}

// ---------------------------------------------------------------------------
void LyricsWidget::clearAll()
{
    // Remove all line labels (synced mode)
    for (QLabel *l : m_labels) {
        m_layout->removeWidget(l);
        delete l;
    }
    m_labels.clear();
    m_lines.clear();
    m_activeLine = -1;

    // Also remove ALL remaining items from the layout (unsynced label, stretches)
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

// ---------------------------------------------------------------------------
void LyricsWidget::showSynced(const QList<LyricLine> &lines)
{
    clearAll();
    m_mode  = Mode::Synced;
    m_lines = lines;

    m_noLyricsLabel->hide();
    m_scroll->show();

    // Top spacer so the first line can be centred
    m_layout->addStretch(1);

    for (const LyricLine &line : lines) {
        auto *lbl = new QLabel(line.text.isEmpty() ? "·" : line.text, m_container);
        lbl->setAlignment(Qt::AlignCenter);
        lbl->setWordWrap(true);
        lbl->setStyleSheet(kStyleNone);
        m_layout->addWidget(lbl);
        m_labels << lbl;
    }

    // Bottom spacer to mirror the top
    m_layout->addStretch(1);

    m_scroll->verticalScrollBar()->setValue(0);
}

// ---------------------------------------------------------------------------
void LyricsWidget::showUnsynced(const QString &text)
{
    clearAll();
    m_mode = Mode::Unsynced;

    m_noLyricsLabel->hide();
    m_scroll->show();

    auto *lbl = new QLabel(text, m_container);
    lbl->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    lbl->setWordWrap(true);
    lbl->setStyleSheet(kStyleBase);
    m_layout->addWidget(lbl);
    m_layout->addStretch(1);

    m_scroll->verticalScrollBar()->setValue(0);
}

// ---------------------------------------------------------------------------
void LyricsWidget::showNoLyrics()
{
    clearAll();
    m_mode = Mode::None;
    m_scroll->hide();
    m_noLyricsLabel->show();
}

// ---------------------------------------------------------------------------
// Called on every position tick.  Only active in synced mode.
void LyricsWidget::setPosition(qint64 ms)
{
    if (m_mode != Mode::Synced || m_lines.isEmpty()) return;

    // Find the last line whose timestamp <= current position.
    // Binary search since lines are sorted.
    int newActive = -1;
    int lo = 0, hi = m_lines.size() - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (m_lines[mid].ms <= ms) {
            newActive = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }

    if (newActive == m_activeLine) return;

    // De-style previous active line
    if (m_activeLine >= 0 && m_activeLine < m_labels.size())
        m_labels[m_activeLine]->setStyleSheet(kStyleBase);

    m_activeLine = newActive;

    if (m_activeLine >= 0 && m_activeLine < m_labels.size()) {
        m_labels[m_activeLine]->setStyleSheet(kStyleActive);
        scrollToActive(true);
    }
}

// ---------------------------------------------------------------------------
void LyricsWidget::scrollToActive(bool animate)
{
    if (m_activeLine < 0 || m_activeLine >= m_labels.size()) return;

    QLabel *lbl = m_labels[m_activeLine];

    // We want the label's centre to sit at the viewport's centre.
    // QScrollArea measures scroll position as the top of the visible area,
    // so target = labelCentreInContainer - halfViewportHeight.
    int labelCentre = lbl->y() + lbl->height() / 2;
    int halfView    = m_scroll->viewport()->height() / 2;
    int target      = qMax(0, labelCentre - halfView);
    int maxScroll   = m_scroll->verticalScrollBar()->maximum();
    target = qMin(target, maxScroll);

    if (!animate) {
        m_scroll->verticalScrollBar()->setValue(target);
        return;
    }

    auto *anim = new QPropertyAnimation(m_scroll->verticalScrollBar(), "value", this);
    anim->setDuration(300);
    anim->setEasingCurve(QEasingCurve::InOutCubic);
    anim->setStartValue(m_scroll->verticalScrollBar()->value());
    anim->setEndValue(target);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}
