#include "lyricswidget.h"

#include <QScrollBar>
#include <QPropertyAnimation>
#include <QSettings>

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
    reloadSettings();
}

// ---------------------------------------------------------------------------
void LyricsWidget::clearAll()
{
    // Remove all line labels (synced mode)
    for (QLabel *l : m_labels) {
        if (!l) continue;   // blank (gap) lines have no label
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
        // Blank (gap) lines get no label — they're never focused. nullptr
        // keeps m_labels index-aligned with m_lines.
        if (line.text.isEmpty()) {
            m_labels << nullptr;
            continue;
        }
        auto *lbl = new QLabel(line.text, m_container);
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

void LyricsWidget::showMessage(const QString &text)
{
    clearAll();
    m_mode = Mode::None;
    m_scroll->hide();
    m_noLyricsLabel->setText(text);
    m_noLyricsLabel->show();
}

void LyricsWidget::showNoLyrics()     { showMessage("No Lyrics Found"); }
void LyricsWidget::showInstrumental() { showMessage("Instrumental"); }

// ---------------------------------------------------------------------------
// Called on every position tick.  Only active in synced mode.
void LyricsWidget::setPosition(qint64 ms)
{
    m_lastPositionMs = ms;
    if (m_mode != Mode::Synced || m_lines.isEmpty()) return;

    // Positive offset = highlight earlier, so push the clock forward.
    const qint64 linePos = ms + m_lineOffsetMs;

    int newActive = -1;
    int lo = 0, hi = m_lines.size() - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (m_lines[mid].ms <= linePos) {
            newActive = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }

    // Gap rule: focus nothing if the line we landed on is blank, or has a
    // line-end timestamp that playback has already passed. Focus returns
    // when the next content line's start time is reached.
    if (newActive >= 0) {
        const LyricLine &cur = m_lines[newActive];
        const bool blank    = cur.text.isEmpty();
        const bool finished = cur.endMs > cur.ms && linePos >= cur.endMs;
        if (blank || finished)
            newActive = -1;
    }

    bool lineChanged = (newActive != m_activeLine);

    if (lineChanged) {
        // De-style previous active line; restore plain text if it was eLRC
        if (m_activeLine >= 0 && m_activeLine < m_labels.size()) {
            m_labels[m_activeLine]->setStyleSheet(kStyleBase);
            if (!m_lines[m_activeLine].words.isEmpty())
                m_labels[m_activeLine]->setText(m_lines[m_activeLine].text);
        }

        m_activeLine = newActive;

        // newActive == -1 → nothing styled, no scroll
        if (m_activeLine >= 0 && m_activeLine < m_labels.size()) {
            m_labels[m_activeLine]->setStyleSheet(kStyleActive);
            scrollToActive(true);
        }
    }

    // Per-tick word highlight update — runs every tick for active eLRC lines
    if (m_activeLine >= 0 && m_activeLine < m_labels.size()
        && !m_lines[m_activeLine].words.isEmpty())
        updateWordHighlight(ms);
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
void LyricsWidget::updateWordHighlight(qint64 ms)
{
    const LyricLine &line = m_lines[m_activeLine];
    QLabel *lbl = m_labels[m_activeLine];
    const qint64 wordPos = ms + m_wordOffsetMs;   // + = words light up earlier

    QString html;
    for (const LyricWord &w : line.words) {
        QString esc = w.text.toHtmlEscaped();
        if (w.ms <= wordPos)
            html += "<span style=\"color:rgba(255,255,255,1.0);\">" + esc + "</span> ";
        else
            html += "<span style=\"color:rgba(255,255,255,0.3);\">" + esc + "</span> ";
    }
    lbl->setText(html.trimmed());
}

void LyricsWidget::reloadSettings()
{
    QSettings s("MusicPlayer", "musicplayer");
    m_lineOffsetMs = s.value("lyrics/lineOffsetMs", 0).toLongLong();
    m_wordOffsetMs = s.value("lyrics/wordOffsetMs", 0).toLongLong();
    setPosition(m_lastPositionMs);   // apply now, even while paused
}
