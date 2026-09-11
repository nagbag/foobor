#include "artistinfowidget.h"
#include <QDesktopServices>

ArtistInfoWidget::ArtistInfoWidget(QWidget *parent)
    : QTextBrowser(parent)
{
    setOpenLinks(false);   // we handle clicks ourselves
    setReadOnly(true);
    applyBaseStyle();

    connect(this, &QTextBrowser::anchorClicked, this, [this](const QUrl &url){
        if (url.scheme() == "person")
            emit personLinkClicked(url.path());
    });
}

void ArtistInfoWidget::applyBaseStyle()
{
    setStyleSheet(
        "QTextBrowser {"
        "  background: transparent;"
        "  color: #e0e0e0;"
        "  border: none;"
        "  font-size: 12px;"
        "}"
        "QScrollBar:vertical { background: transparent; width: 6px; margin: 0; border-radius: 3px; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,0.25); border-radius: 3px; min-height: 24px; }"
        "QScrollBar::handle:vertical:hover { background: rgba(255,255,255,0.4); }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        );
    document()->setDefaultStyleSheet(
        "body  { color: #e0e0e0; margin: 8px; }"
        "h2    { color: #ffffff; font-size: 14px; margin-bottom: 2px; }"
        "h3    { color: #cccccc; font-size: 12px; margin: 6px 0 2px 0; }"
        ".dim  { color: #888888; }"
        "a     { color: #aaddff; text-decoration: none; }"
        "ul    { margin: 2px 0 4px 16px; padding: 0; }"
        "li    { margin: 1px 0; }"
        ".section { margin-top: 10px; border-top: 1px solid rgba(255,255,255,0.1);"
        "           padding-top: 6px; }"
        );
}

void ArtistInfoWidget::clear()
{
    QTextBrowser::clear();
}
bool ArtistInfoWidget::hasBandInfo(int artistId, Database *db)
{
    return !db->membersOfBand(artistId).isEmpty();
}
// ---------------------------------------------------------------------------
void ArtistInfoWidget::showBandPage(int artistId, Database *db)
{
    m_currentArtistId = artistId;
    m_currentDb       = db;
    m_currentAlbumTitle.clear();
    setHtml(renderBandPage(artistId, db, 0));
}

void ArtistInfoWidget::showPersonPage(const QString &personName, Database *db)
{
    setHtml(renderPersonPage(personName, db));
}

// ---------------------------------------------------------------------------
static QString tenureStr(int start, int end)
{
    if (start == 0 && end == 0) return {};
    QString s = start ? QString::number(start) : "?";
    QString e = end   ? QString::number(end)   : "present";
    return s + "–" + e;
}
// Instrument sort priority: lower = earlier
static int instrumentPriority(const QString &instr)
{
    const QString s = instr.toLower();
    if (s.contains("lead vocal") || s == "vocals" || s == "voice") return 0;
    if (s.contains("vocal") || s.contains("singing"))              return 1;
    if (s.contains("lead guitar"))                                  return 2;
    if (s.contains("rhythm guitar"))                                return 3;
    if (s.contains("guitar"))                                       return 4;
    if (s.contains("bass"))                                         return 5;
    if (s.contains("drum") || s.contains("percussion"))            return 6;
    return 99;
}

// Given all BandMember rows for one person, format as:
// "lead vocals – 2014–present, guitars – 2014, bass – 2014"
// Roles sharing the same tenure are grouped: "guitars, bass – 2014"
static QString formatRoles(QList<Database::BandMember> rows, bool showTenure = true)
{
    // Sort rows by instrument priority
    std::sort(rows.begin(), rows.end(), [](const Database::BandMember &a,
                                           const Database::BandMember &b){
        return instrumentPriority(a.instrument) < instrumentPriority(b.instrument);
    });

    // Group by tenure string so identical date ranges collapse
    // Use a list (not map) to preserve instrument-priority order of first occurrence
    QList<QPair<QString, QStringList>> byTenure; // tenure -> [instruments]
    for (const Database::BandMember &row : rows) {
        QString t = tenureStr(row.startYear, row.endYear);
        bool found = false;
        for (auto &pair : byTenure) {
            if (pair.first == t) {
                pair.second << row.instrument;
                found = true;
                break;
            }
        }
        if (!found)
            byTenure << qMakePair(t, QStringList{row.instrument});
    }

    QStringList parts;
    for (const auto &pair : byTenure) {
        QString instrs = pair.second.join(", ");
        if (!showTenure || pair.first.isEmpty())
            parts << instrs;
        else
            parts << instrs + " \u2013 " + pair.first;
    }
    return parts.join("; ");
}
// Returns only the BandMember rows active during the given year.
// If year==0, returns all rows unchanged.
static QList<Database::BandMember> rowsActiveInYear(
    const QList<Database::BandMember> &rows, int year)
{
    if (year == 0) return rows;
    QList<Database::BandMember> result;
    for (const Database::BandMember &r : rows) {
        int s = r.startYear;
        int e = r.endYear;
        if (s > 0 && year < s) continue;
        if (e > 0 && year > e) continue;
        result << r;
    }
    return result;
}
// Is this person currently active? (any role with endYear == 0)
static bool isCurrent(const QList<Database::BandMember> &rows)
{
    for (const Database::BandMember &r : rows)
        if (r.endYear == 0 && r.startYear > 0)
            return true;
    return false;
}

// Primary instrument priority for a person (used for inter-person sorting)
static int personPriority(const QList<Database::BandMember> &rows)
{
    int best = 99;
    for (const Database::BandMember &r : rows)
        best = qMin(best, instrumentPriority(r.instrument));
    return best;
}
// ---------------------------------------------------------------------------
QString ArtistInfoWidget::renderBandPage(int artistId, Database *db, int year, const QString &albumTitle)
{
    Artist band = db->artistById(artistId);
    if (band.id < 0) return {};

    QString html;
    QString header = albumTitle.isEmpty() ? band.name : band.name + " - " + albumTitle;
    html += QString("<h2>%1</h2>").arg(header.toHtmlEscaped());

    // Returns true if this person was active during the given year.
    // year==0 means no filter (show everyone).
    auto activeInYear = [](const QList<Database::BandMember> &rows, int yr) -> bool {
        if (yr == 0) return true;
        for (const Database::BandMember &r : rows) {
            int s = r.startYear;
            int e = r.endYear;   // 0 = present
            if (s > 0 && yr < s) continue;
            if (e > 0 && yr > e) continue;
            return true;
        }
        return false;
    };

    // ── Members ──────────────────────────────────────────────────────────
    QList<Database::BandMember> members = db->membersOfBand(artistId);
    QMap<QString, QList<Database::BandMember>> byPerson;
    for (const Database::BandMember &m : members)
        byPerson[m.personName] << m;

    if (!members.isEmpty()) {

        // Split into current / former, each sorted by instrument priority
        using PersonEntry = QPair<QString, QList<Database::BandMember>>;
        QList<PersonEntry> current, former;
        for (auto it = byPerson.constBegin(); it != byPerson.constEnd(); ++it) {
            if (!activeInYear(it.value(), year)) continue;  // skip if not on this album
            if (year > 0 || isCurrent(it.value()))          // year filter = no former split
                current << qMakePair(it.key(), it.value());
            else
                former << qMakePair(it.key(), it.value());
        }

        auto byInstrument = [](const PersonEntry &a, const PersonEntry &b){
            return personPriority(a.second) < personPriority(b.second);
        };
        std::sort(current.begin(), current.end(), byInstrument);
        std::sort(former.begin(),  former.end(),  byInstrument);

        auto renderPerson = [&](const PersonEntry &pe) {
            const QString &name = pe.first;
            QString link = QString("<a href='person:%1'>%2</a>")
                               .arg(name.toHtmlEscaped(), name.toHtmlEscaped());
            // When filtering by year: trim to active roles only, hide tenure dates
            QList<Database::BandMember> activeRows = rowsActiveInYear(pe.second, year);
            QString roles = formatRoles(activeRows, year == 0).toHtmlEscaped();
            html += QString("<li>%1 <span class='dim'>(%2)</span></li>").arg(link, roles);
        };

        html += "<div class='section'><h3>Members</h3>";
        if (!current.isEmpty()) {
            html += "<ul>";
            for (const PersonEntry &pe : current) renderPerson(pe);
            html += "</ul>";
        }
        if (!former.isEmpty()) {
            html += "<h3 style='margin-top:6px'>Former members</h3><ul>";
            for (const PersonEntry &pe : former) renderPerson(pe);
            html += "</ul>";
        }
        html += "</div>";
    }

    // ── Per-member outside activity ───────────────────────────────────────
    // Only show members who have activity outside this band.
    if (!members.isEmpty()) {
        // Deduplicate person names (same person can appear multiple times
        // with different instruments/tenures).
        QStringList personNames;
        for (auto it = byPerson.constBegin(); it != byPerson.constEnd(); ++it)
            if (activeInYear(it.value(), year))
                personNames << it.key();

        QString activityHtml;
        for (const QString &name : personNames) {
            // Bands this person is in, excluding the current band
            QList<Database::BandMember> otherBands = db->bandsForPerson(name);
            QList<Database::FeaturedCredit> credits = db->featuredCreditsForPerson(name);

            // Filter out the current band from otherBands
            QList<Database::BandMember> filtered;
            for (const Database::BandMember &b : otherBands)
                if (b.artistId != artistId)
                    filtered << b;

            if (filtered.isEmpty() && credits.isEmpty())
                continue;

            // Summarise this person's roles in THIS band for the subtitle
            QList<Database::BandMember> activeRows = rowsActiveInYear(byPerson.value(name), year);
            QString rolesSummary = formatRoles(activeRows, year == 0).toHtmlEscaped();
            QString isCur = (year == 0 && !isCurrent(byPerson.value(name))) ? "former " : "";
            QString subtitle = rolesSummary.isEmpty()
                                   ? QString()
                                   : QString(" <span class='dim'>(%1%2)</span>").arg(isCur, rolesSummary);

            QString link = QString("<a href='person:%1'>%2</a>")
                               .arg(name.toHtmlEscaped(), name.toHtmlEscaped());
            activityHtml += QString("<li><b>%1</b>%2<ul>").arg(link, subtitle);

            // Group other-band memberships by band
            QMap<int, QList<Database::BandMember>> byBand;
            for (const Database::BandMember &b : filtered)
                byBand[b.artistId] << b;

            for (auto it = byBand.constBegin(); it != byBand.constEnd(); ++it) {
                Artist otherBand = db->artistById(it.key());
                // Collect instruments across rows for this band
                QStringList instrs;
                int minStart = 0, maxEnd = 0;
                bool openEnded = false;
                for (const Database::BandMember &b : it.value()) {
                    if (!b.instrument.isEmpty() && !instrs.contains(b.instrument))
                        instrs << b.instrument;
                    if (b.startYear && (!minStart || b.startYear < minStart))
                        minStart = b.startYear;
                    if (b.endYear == 0) openEnded = true;
                    else if (b.endYear > maxEnd) maxEnd = b.endYear;
                }
                QString t = tenureStr(minStart, openEnded ? 0 : maxEnd);
                QString detail;
                if (!instrs.isEmpty()) detail += instrs.join(", ");
                if (!t.isEmpty()) detail += (detail.isEmpty() ? "" : ", ") + t;
                if (!detail.isEmpty())
                    detail = QString(" <span class='dim'>(%1)</span>").arg(detail.toHtmlEscaped());
                activityHtml += QString("<li>Member of %1%2</li>")
                                    .arg(otherBand.name.toHtmlEscaped(), detail);
            }

            for (const Database::FeaturedCredit &c : credits) {
                activityHtml += QString("<li><span class='dim'>Featured on</span> "
                                        "%1 – <i>%2</i> (%3)</li>")
                                    .arg(c.bandName.toHtmlEscaped(),
                                         c.albumTitle.toHtmlEscaped(),
                                         c.year ? QString::number(c.year) : "?");
            }

            activityHtml += "</ul></li>";
        }

        if (!activityHtml.isEmpty()) {
            html += "<div class='section'><h3>Member activity outside this band</h3><ul>";
            html += activityHtml;
            html += "</ul></div>";
        }
    }

    return "<html><body>" + html + "</body></html>";
}

// ---------------------------------------------------------------------------
QString ArtistInfoWidget::renderPersonPage(const QString &personName, Database *db)
{
    QString html;
    html += QString("<h2>%1</h2>").arg(personName.toHtmlEscaped());

    // ── Band memberships ──────────────────────────────────────────────────
    QList<Database::BandMember> bands = db->bandsForPerson(personName);
    if (!bands.isEmpty()) {
        // Group by band
        QMap<int, QList<Database::BandMember>> byBand;
        for (const Database::BandMember &b : bands)
            byBand[b.artistId] << b;

        html += "<div class='section'><h3>Member of</h3><ul>";
        for (auto it = byBand.constBegin(); it != byBand.constEnd(); ++it) {
            Artist band = db->artistById(it.key());
            QStringList instrs;
            int minStart = 0, maxEnd = 0;
            bool openEnded = false;
            for (const Database::BandMember &b : it.value()) {
                if (!b.instrument.isEmpty() && !instrs.contains(b.instrument))
                    instrs << b.instrument;
                if (b.startYear && (!minStart || b.startYear < minStart))
                    minStart = b.startYear;
                if (b.endYear == 0) openEnded = true;
                else if (b.endYear > maxEnd) maxEnd = b.endYear;
            }
            QString t = tenureStr(minStart, openEnded ? 0 : maxEnd);
            QString detail;
            if (!instrs.isEmpty()) detail += instrs.join(", ");
            if (!t.isEmpty()) detail += (detail.isEmpty() ? "" : ", ") + t;
            if (!detail.isEmpty())
                detail = QString(" <span class='dim'>(%1)</span>").arg(detail.toHtmlEscaped());

            // Albums for this band
            QList<Album> bandAlbums = db->albumsByArtist(it.key());
            QString albumLine;
            QStringList albumStrs;
            for (const Album &a : bandAlbums)
                albumStrs << QString("<i>%1</i> (%2)")
                                 .arg(a.title.toHtmlEscaped(),
                                      a.year ? QString::number(a.year) : "?");
            if (!albumStrs.isEmpty())
                albumLine = QString("<br><span class='dim' style='margin-left:12px'>%1</span>")
                                .arg(albumStrs.join(", "));

            html += QString("<li>%1%2%3</li>")
                        .arg(band.name.toHtmlEscaped(), detail, albumLine);
        }
        html += "</ul></div>";
    }

    // ── Featured credits ──────────────────────────────────────────────────
    QList<Database::FeaturedCredit> credits = db->featuredCreditsForPerson(personName);
    if (!credits.isEmpty()) {
        html += "<div class='section'><h3>Featured on</h3><ul>";
        for (const Database::FeaturedCredit &c : credits) {
            html += QString("<li>%1 – <i>%2</i>, \"%3\" (%4)</li>")
                        .arg(c.bandName.toHtmlEscaped(),
                             c.albumTitle.toHtmlEscaped(),
                             c.trackTitle.toHtmlEscaped(),
                             c.year ? QString::number(c.year) : "?");
        }
        html += "</ul></div>";
    }

    if (bands.isEmpty() && credits.isEmpty())
        html += "<p class='dim'>No data found.</p>";

    return "<html><body>" + html + "</body></html>";
}
void ArtistInfoWidget::filterToYear(int year, const QString &albumTitle)
{
    m_currentAlbumTitle = albumTitle;
    if (m_currentArtistId > 0 && m_currentDb)
        setHtml(renderBandPage(m_currentArtistId, m_currentDb, year, m_currentAlbumTitle));
}
