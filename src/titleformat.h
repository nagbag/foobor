#pragma once
// titleformat.h — foobar2000-compatible title formatting parser
// Drop-in replacement for PlaylistWidget::resolveFormat()
//
// Supported syntax:
//   %field%          — metadata field
//   [...]            — conditional block (empty if all fields inside are empty)
//   $func(a,b,...)   — built-in functions (see TitleFormatter::evaluate())
//   'text'           — literal text (escapes % $ [ ] special chars)

#include <QString>
#include <QStringList>
#include <QHash>
#include <functional>

// The track info that the formatter resolves against.
// Matches your PlaylistEntry fields — pass them in via TitleFormatTrack.
struct TitleFormatTrack {
    QHash<QString, QString> fields; // all tags, keys lowercase

    // Convenience builder from PlaylistEntry
    // Usage: TitleFormatTrack t = TitleFormatTrack::fromEntry(entry);
    static TitleFormatTrack fromEntry(const struct PlaylistEntry &e);
};

class TitleFormatter
{
public:
    // Main entry point. Returns the formatted string.
    // fmt    — the format expression, e.g. "$upper(%artist%) - [%album% ]%title%"
    // track  — the track metadata
    static QString evaluate(const QString &fmt, const TitleFormatTrack &track);

private:
    // Internal parser state
    struct Context {
        const QString        &src;
        int                   pos;
        const TitleFormatTrack &track;
    };

    // Returns {text, hadContent} where hadContent=true if any field was non-empty
    struct Result {
        QString text;
        bool    defined; // true if at least one %field% resolved to non-empty
    };

    static Result  parseExpr   (Context &ctx, QChar stopAt = QChar());
    static Result  parseField  (Context &ctx);               // %field%
    static Result  parseConditional(Context &ctx);           // [...]
    static Result  parseFunc   (Context &ctx);               // $name(...)
    static QString callFunc    (const QString &name, const QStringList &args,
                            const TitleFormatTrack &track);

    // Built-in functions
    static QString fnIf        (const QStringList &a);
    static QString fnIf2       (const QStringList &a);
    static QString fnIfEqual   (const QStringList &a);
    static QString fnIfGreater (const QStringList &a);
    static QString fnSelect    (const QStringList &a);
    static QString fnUpper     (const QStringList &a);
    static QString fnLower     (const QStringList &a);
    static QString fnLen       (const QStringList &a);
    static QString fnLeft      (const QStringList &a);
    static QString fnRight     (const QStringList &a);
    static QString fnMid       (const QStringList &a);
    static QString fnNum       (const QStringList &a);
    static QString fnPad       (const QStringList &a);
    static QString fnPadRight  (const QStringList &a);
    static QString fnTrim      (const QStringList &a);
    static QString fnLtrim     (const QStringList &a);
    static QString fnRtrim     (const QStringList &a);
    static QString fnReplace   (const QStringList &a);
    static QString fnStrstr    (const QStringList &a);
    static QString fnStrchr    (const QStringList &a);
    static QString fnStrrchr   (const QStringList &a);
    static QString fnStrcmp   (const QStringList &a);
    static QString fnStricmp  (const QStringList &a);
    static QString fnAdd       (const QStringList &a);
    static QString fnSub       (const QStringList &a);
    static QString fnMul       (const QStringList &a);
    static QString fnDiv       (const QStringList &a);
    static QString fnMod       (const QStringList &a);
    static QString fnMax       (const QStringList &a);
    static QString fnMin       (const QStringList &a);
    static QString fnGreater   (const QStringList &a);
    static QString fnNot       (const QStringList &a);
    static QString fnAnd       (const QStringList &a);
    static QString fnOr        (const QStringList &a);
    static QString fnXor       (const QStringList &a);
    static QString fnCat       (const QStringList &a);
    static QString fnCrlf      (const QStringList &a);
    static QString fnFixPrefix (const QStringList &a, bool move);
    static QString fnAbbr      (const QStringList &a);
    static QString fnAnsi      (const QStringList &a);
    static QString fnAscii     (const QStringList &a);
    static QString fnChar      (const QStringList &a);
    static QString fnRoman     (const QStringList &a);
    static QString fnRepeat    (const QStringList &a);
    static QString fnRev       (const QStringList &a);
    static QString fnProgress  (const QStringList &a);
    static QString fnSubstr    (const QStringList &a);
};
