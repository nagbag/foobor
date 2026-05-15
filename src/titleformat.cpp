#include "titleformat.h"
#include "playlistWidget.h" // for PlaylistEntry

#include <QFileInfo>
#include <QDir>
#include <QtMath>
#include <algorithm>

// ---------------------------------------------------------------------------
// TitleFormatTrack — build from PlaylistEntry
// ---------------------------------------------------------------------------

TitleFormatTrack TitleFormatTrack::fromEntry(const PlaylistEntry &e)
{
    TitleFormatTrack t;
    auto &f = t.fields;

    f["title"]     = e.title;
    f["artist"]    = e.artist;
    f["album"]     = e.album;
    f["genre"]     = e.genre;
    f["year"]      = e.year > 0 ? QString::number(e.year) : QString();
    f["date"]      = e.year > 0 ? QString::number(e.year) : QString();
    f["track"]     = e.trackNumber > 0 ? QString::number(e.trackNumber) : QString();
    f["tracknumber"] = f["track"];
    f["disc"]      = e.discNumber > 1 ? QString::number(e.discNumber) : QString();
    f["discnumber"] = f["disc"];
    f["playcount"] = QString::number(e.playCount);

    // duration in seconds and formatted
    int totalSec = e.durationMs / 1000;
    f["length_seconds"] = QString::number(totalSec);
    f["length"] = QString("%1:%2")
                      .arg(totalSec / 60)
                      .arg(totalSec % 60, 2, 10, QChar('0'));
    // our custom %duration% alias
    f["duration"] = f["length"];

    // file path fields
    QFileInfo fi(e.filePath);
    f["path"]          = e.filePath;
    f["filename"]      = fi.completeBaseName();
    f["filename_ext"]  = fi.fileName();
    f["directoryname"] = fi.dir().dirName();
    f["ext"]           = fi.suffix().toLower();

    // art
    if (!e.artPath.isEmpty())
        f["artpath"] = e.artPath;

    // merge any extra tags (keys already lowercase from tagLoader)
    for (auto it = e.extraTags.cbegin(); it != e.extraTags.cend(); ++it)
        f.insert(it.key(), it.value());

    return t;
}

// ---------------------------------------------------------------------------
// Public entry point
// ---------------------------------------------------------------------------

QString TitleFormatter::evaluate(const QString &fmt, const TitleFormatTrack &track)
{
    Context ctx{fmt, 0, track};
    return parseExpr(ctx).text;
}

// ---------------------------------------------------------------------------
// Core parser
// ---------------------------------------------------------------------------

// parseExpr: parse until stopAt char (or end of string).
// stopAt is used to stop inside [...] at ']', inside func args at ',' or ')'.
TitleFormatter::Result TitleFormatter::parseExpr(Context &ctx, QChar stopAt)
{
    QString out;
    bool defined = false;

    while (ctx.pos < ctx.src.size()) {
        QChar c = ctx.src[ctx.pos];

        if (!stopAt.isNull() && c == stopAt)
            break;
        // Also stop at ',' or ')' when inside function args
        if (stopAt == ')' && (c == ',' || c == ')'))
            break;

        if (c == '%') {
            // field reference
            ctx.pos++; // skip opening %
            Result r = parseField(ctx);
            out += r.text;
            if (r.defined) defined = true;
        }
        else if (c == '[') {
            ctx.pos++; // skip [
            Result r = parseConditional(ctx);
            // ']' consumed inside parseConditional
            out += r.text;
            if (r.defined) defined = true;
        }
        else if (c == '$') {
            ctx.pos++; // skip $
            Result r = parseFunc(ctx);
            out += r.text;
            if (r.defined) defined = true;
        }
        else if (c == '\'') {
            // literal escape: 'text' → text verbatim
            ctx.pos++; // skip opening '
            while (ctx.pos < ctx.src.size() && ctx.src[ctx.pos] != '\'') {
                out += ctx.src[ctx.pos++];
            }
            if (ctx.pos < ctx.src.size())
                ctx.pos++; // skip closing '
        }
        else {
            out += c;
            ctx.pos++;
        }
    }

    return {out, defined};
}

// parseField: we've consumed the opening '%', now read fieldname until closing '%'
TitleFormatter::Result TitleFormatter::parseField(Context &ctx)
{
    int start = ctx.pos;
    while (ctx.pos < ctx.src.size() && ctx.src[ctx.pos] != '%')
        ctx.pos++;
    QString name = ctx.src.mid(start, ctx.pos - start).toLower();
    if (ctx.pos < ctx.src.size())
        ctx.pos++; // skip closing %

    QString val = ctx.track.fields.value(name, QString());
    return {val, !val.isEmpty()};
}

// parseConditional: we've consumed '[', parse until ']'
// Output is suppressed entirely if no field inside resolved to non-empty
TitleFormatter::Result TitleFormatter::parseConditional(Context &ctx)
{
    Result r = parseExpr(ctx, ']');
    if (ctx.pos < ctx.src.size() && ctx.src[ctx.pos] == ']')
        ctx.pos++; // consume ']'

    if (!r.defined)
        return {"", false};
    return r;
}

// parseFunc: we've consumed '$', now read func name and args
TitleFormatter::Result TitleFormatter::parseFunc(Context &ctx)
{
    // read function name (alphanumeric + _)
    int start = ctx.pos;
    while (ctx.pos < ctx.src.size() &&
           (ctx.src[ctx.pos].isLetterOrNumber() || ctx.src[ctx.pos] == '_'))
        ctx.pos++;
    QString name = ctx.src.mid(start, ctx.pos - start).toLower();

    QStringList args;
    if (ctx.pos < ctx.src.size() && ctx.src[ctx.pos] == '(') {
        ctx.pos++; // skip '('
        // parse comma-separated args until ')'
        while (ctx.pos < ctx.src.size() && ctx.src[ctx.pos] != ')') {
            Result argResult = parseExpr(ctx, ')');
            args.append(argResult.text);
            if (ctx.pos < ctx.src.size() && ctx.src[ctx.pos] == ',')
                ctx.pos++; // skip ','
        }
        if (ctx.pos < ctx.src.size())
            ctx.pos++; // skip ')'
    }

    QString result = callFunc(name, args, ctx.track);
    return {result, !result.isEmpty()};
}

// ---------------------------------------------------------------------------
// Function dispatch
// ---------------------------------------------------------------------------

QString TitleFormatter::callFunc(const QString &name, const QStringList &a,
                                 const TitleFormatTrack &track)
{
    // Conditionals
    if (name == "if")          return fnIf(a);
    if (name == "if2")         return fnIf2(a);
    if (name == "ifequal")     return fnIfEqual(a);
    if (name == "ifgreater")   return fnIfGreater(a);
    if (name == "iflonger")    return (a.size()>=3 && a[0].length() > a[1].toInt()) ? a[2] : (a.size()>=4 ? a[3] : "");
    if (name == "select")      return fnSelect(a);

    // String manipulation
    if (name == "upper")       return fnUpper(a);
    if (name == "lower")       return fnLower(a);
    if (name == "len")         return fnLen(a);
    if (name == "len2")        return fnLen(a); // same
    if (name == "left")        return fnLeft(a);
    if (name == "right")       return fnRight(a);
    if (name == "mid")         return fnMid(a);
    if (name == "substr")      return fnSubstr(a);
    if (name == "trim")        return fnTrim(a);
    if (name == "ltrim")       return fnLtrim(a);
    if (name == "rtrim")       return fnRtrim(a);
    if (name == "replace")     return fnReplace(a);
    if (name == "insert")      return (a.size()>=3) ? a[0].left(a[2].toInt()) + a[1] + a[0].mid(a[2].toInt()) : "";
    if (name == "repeat")      return fnRepeat(a);
    if (name == "rev" || name == "reverse") return fnRev(a);
    if (name == "cat")         return fnCat(a);
    if (name == "crlf")        return fnCrlf(a);
    if (name == "abbr")        return fnAbbr(a);
    if (name == "ansi")        return fnAnsi(a);
    if (name == "ascii")       return fnAscii(a);
    if (name == "char")        return fnChar(a);
    if (name == "roman")       return fnRoman(a);

    // Padding / number formatting
    if (name == "num")         return fnNum(a);
    if (name == "pad")         return fnPad(a);
    if (name == "pad_right")   return fnPadRight(a);
    if (name == "padcut")      return (a.size()>=2) ? a[0].left(a[1].toInt()).leftJustified(a[1].toInt()) : "";
    if (name == "padcut_right")return (a.size()>=2) ? a[0].left(a[1].toInt()).rightJustified(a[1].toInt()) : "";

    // Search
    if (name == "strstr")      return fnStrstr(a);
    if (name == "strrchr")     return fnStrrchr(a);
    if (name == "strchr")      return fnStrchr(a);
    if (name == "strcmp")      return fnStrcmp(a);
    if (name == "stricmp")     return fnStricmp(a);
    if (name == "strcmppartial") return (a.size()>=2 && a[0].startsWith(a[1], Qt::CaseSensitive)) ? "1" : "0";
    if (name == "stricmppartial") return (a.size()>=2 && a[0].startsWith(a[1], Qt::CaseInsensitive)) ? "1" : "0";

    // Arithmetic
    if (name == "add")         return fnAdd(a);
    if (name == "sub")         return fnSub(a);
    if (name == "mul")         return fnMul(a);
    if (name == "div")         return fnDiv(a);
    if (name == "mod")         return fnMod(a);
    if (name == "max")         return fnMax(a);
    if (name == "min")         return fnMin(a);
    if (name == "greater")     return fnGreater(a);
    if (name == "abs")         return (a.size()>=1) ? QString::number(qAbs(a[0].toLongLong())) : "";

    // Boolean (foobar: empty string = false, "1" = true but any non-empty = truthy)
    if (name == "not")         return fnNot(a);
    if (name == "and")         return fnAnd(a);
    if (name == "or")          return fnOr(a);
    if (name == "xor")         return fnXor(a);

    // Prefix helpers
    if (name == "fix_prefix")  return fnFixPrefix(a, false);
    if (name == "move_the")    return fnFixPrefix(a, true);

    // Progress bar
    if (name == "progress")    return fnProgress(a);
    if (name == "progress2")   return fnProgress(a);

    // Field existence check
    if (name == "meta_test")  return (!a.isEmpty() && !track.fields.value(a[0].toLower()).isEmpty()) ? "1" : "";
    if (name == "if_defined") {
        if (a.size() < 2) return "";
        return !a[0].isEmpty() ? a[1] : (a.size()>=3 ? a[2] : "");
    }

    // Misc
    if (name == "set" || name == "get") return ""; // variables — no-op (would need mutable state)

    return ""; // unknown function
}

// ---------------------------------------------------------------------------
// Conditionals
// ---------------------------------------------------------------------------

QString TitleFormatter::fnIf(const QStringList &a)
{
    if (a.size() < 2) return "";
    return !a[0].isEmpty() ? a[1] : (a.size() >= 3 ? a[2] : "");
}

QString TitleFormatter::fnIf2(const QStringList &a)
{
    // returns first non-empty arg
    for (const QString &s : a)
        if (!s.isEmpty()) return s;
    return "";
}

QString TitleFormatter::fnIfEqual(const QStringList &a)
{
    if (a.size() < 4) return "";
    return (a[0].toLongLong() == a[1].toLongLong()) ? a[2] : a[3];
}

QString TitleFormatter::fnIfGreater(const QStringList &a)
{
    if (a.size() < 4) return "";
    return (a[0].toLongLong() > a[1].toLongLong()) ? a[2] : a[3];
}

QString TitleFormatter::fnSelect(const QStringList &a)
{
    if (a.size() < 2) return "";
    int idx = a[0].toInt(); // 1-based
    if (idx >= 1 && idx < a.size())
        return a[idx];
    return "";
}

// ---------------------------------------------------------------------------
// String functions
// ---------------------------------------------------------------------------

QString TitleFormatter::fnUpper(const QStringList &a)  { return a.value(0).toUpper(); }
QString TitleFormatter::fnLower(const QStringList &a)  { return a.value(0).toLower(); }
QString TitleFormatter::fnLen  (const QStringList &a)  { return QString::number(a.value(0).length()); }

QString TitleFormatter::fnLeft(const QStringList &a)
{
    if (a.size() < 2) return "";
    return a[0].left(a[1].toInt());
}

QString TitleFormatter::fnRight(const QStringList &a)
{
    if (a.size() < 2) return "";
    return a[0].right(a[1].toInt());
}

QString TitleFormatter::fnMid(const QStringList &a)
{
    if (a.size() < 2) return "";
    int from = a[1].toInt();
    int len  = a.size() >= 3 ? a[2].toInt() : -1;
    return a[0].mid(from, len);
}

QString TitleFormatter::fnSubstr(const QStringList &a)
{
    // $substr(str, from, to)  — 1-based inclusive
    if (a.size() < 3) return "";
    int from = a[1].toInt() - 1;
    int to   = a[2].toInt();
    if (from < 0) from = 0;
    return a[0].mid(from, to - from);
}

QString TitleFormatter::fnTrim   (const QStringList &a) { return a.value(0).trimmed(); }
QString TitleFormatter::fnLtrim  (const QStringList &a)
{
    QString s = a.value(0);
    int i = 0;
    while (i < s.size() && s[i].isSpace()) i++;
    return s.mid(i);
}
QString TitleFormatter::fnRtrim  (const QStringList &a)
{
    QString s = a.value(0);
    int i = s.size()-1;
    while (i >= 0 && s[i].isSpace()) i--;
    return s.left(i+1);
}

QString TitleFormatter::fnReplace(const QStringList &a)
{
    if (a.size() < 3) return a.value(0);
    QString s = a[0];
    return s.replace(a[1], a[2]);
}

QString TitleFormatter::fnRepeat(const QStringList &a)
{
    if (a.size() < 2) return "";
    int n = a[1].toInt();
    QString out;
    out.reserve(a[0].size() * n);
    for (int i = 0; i < n; ++i) out += a[0];
    return out;
}

QString TitleFormatter::fnRev(const QStringList &a)
{
    if (a.isEmpty()) return "";
    QString s = a[0];
    std::reverse(s.begin(), s.end());
    return s;
}

QString TitleFormatter::fnCat(const QStringList &a)
{
    QString out;
    for (const QString &s : a) out += s;
    return out;
}

QString TitleFormatter::fnCrlf(const QStringList &) { return "\n"; }

QString TitleFormatter::fnAbbr(const QStringList &a)
{
    if (a.isEmpty()) return "";
    QString out;
    bool prevWasSpace = true;
    for (QChar c : a[0]) {
        if (c.isSpace())      { prevWasSpace = true; }
        else if (prevWasSpace){ out += c.toUpper(); prevWasSpace = false; }
    }
    return out;
}

QString TitleFormatter::fnAnsi(const QStringList &a)  { return a.value(0); } // no-op on UTF-8 apps
QString TitleFormatter::fnAscii(const QStringList &a)
{
    if (a.isEmpty()) return "";
    QString out;
    for (QChar c : a[0])
        out += (c.unicode() < 128) ? c : QChar('?');
    return out;
}

QString TitleFormatter::fnChar(const QStringList &a)
{
    if (a.isEmpty()) return "";
    int code = a[0].toInt();
    if (code > 0 && code < 0x10FFFF)
        return QString(QChar(code));
    return "";
}

QString TitleFormatter::fnRoman(const QStringList &a)
{
    if (a.isEmpty()) return "";
    int n = a[0].toInt();
    if (n <= 0 || n > 3999) return a[0];
    static const int    vals[] = {1000,900,500,400,100,90,50,40,10,9,5,4,1};
    static const char *syms[] = {"M","CM","D","CD","C","XC","L","XL","X","IX","V","IV","I"};
    QString out;
    for (int i = 0; i < 13; ++i)
        while (n >= vals[i]) { out += syms[i]; n -= vals[i]; }
    return out;
}

// ---------------------------------------------------------------------------
// Number / padding
// ---------------------------------------------------------------------------

QString TitleFormatter::fnNum(const QStringList &a)
{
    // $num(n, len) — zero-padded integer
    if (a.size() < 2) return a.value(0);
    return QString("%1").arg(a[0].toLongLong(), a[1].toInt(), 10, QChar('0'));
}

QString TitleFormatter::fnPad(const QStringList &a)
{
    // $pad(str, len[, char]) — right-pad (left-justify) with spaces
    if (a.size() < 2) return a.value(0);
    QChar fill = a.size() >= 3 && !a[2].isEmpty() ? a[2][0] : QChar(' ');
    return a[0].leftJustified(a[1].toInt(), fill);
}

QString TitleFormatter::fnPadRight(const QStringList &a)
{
    // $pad_right(str, len[, char]) — left-pad (right-justify)
    if (a.size() < 2) return a.value(0);
    QChar fill = a.size() >= 3 && !a[2].isEmpty() ? a[2][0] : QChar(' ');
    return a[0].rightJustified(a[1].toInt(), fill);
}

// ---------------------------------------------------------------------------
// Search / comparison
// ---------------------------------------------------------------------------

QString TitleFormatter::fnStrstr(const QStringList &a)
{
    if (a.size() < 2) return "";
    int idx = a[0].indexOf(a[1]);
    return idx >= 0 ? QString::number(idx + 1) : ""; // 1-based, empty if not found
}

QString TitleFormatter::fnStrcmp(const QStringList &a)
{
    if (a.size() < 2) return "";
    return a[0].compare(a[1], Qt::CaseSensitive) == 0 ? "1" : "";
}

QString TitleFormatter::fnStricmp(const QStringList &a)
{
    if (a.size() < 2) return "";
    return a[0].compare(a[1], Qt::CaseInsensitive) == 0 ? "1" : "";
}

// ---------------------------------------------------------------------------
// Arithmetic
// ---------------------------------------------------------------------------

QString TitleFormatter::fnAdd(const QStringList &a)
{
    long long v = 0;
    for (const QString &s : a) v += s.toLongLong();
    return QString::number(v);
}

QString TitleFormatter::fnSub(const QStringList &a)
{
    if (a.isEmpty()) return "0";
    long long v = a[0].toLongLong();
    for (int i = 1; i < a.size(); ++i) v -= a[i].toLongLong();
    return QString::number(v);
}

QString TitleFormatter::fnMul(const QStringList &a)
{
    long long v = 1;
    for (const QString &s : a) v *= s.toLongLong();
    return QString::number(v);
}

QString TitleFormatter::fnDiv(const QStringList &a)
{
    if (a.size() < 2 || a[1].toLongLong() == 0) return "0";
    return QString::number(a[0].toLongLong() / a[1].toLongLong());
}

QString TitleFormatter::fnMod(const QStringList &a)
{
    if (a.size() < 2 || a[1].toLongLong() == 0) return "0";
    return QString::number(a[0].toLongLong() % a[1].toLongLong());
}

QString TitleFormatter::fnMax(const QStringList &a)
{
    if (a.isEmpty()) return "";
    long long v = a[0].toLongLong();
    for (int i = 1; i < a.size(); ++i) v = qMax(v, a[i].toLongLong());
    return QString::number(v);
}

QString TitleFormatter::fnMin(const QStringList &a)
{
    if (a.isEmpty()) return "";
    long long v = a[0].toLongLong();
    for (int i = 1; i < a.size(); ++i) v = qMin(v, a[i].toLongLong());
    return QString::number(v);
}

QString TitleFormatter::fnGreater(const QStringList &a)
{
    if (a.size() < 2) return "";
    return a[0].toLongLong() > a[1].toLongLong() ? "1" : "";
}

// ---------------------------------------------------------------------------
// Boolean (foobar: empty = false, non-empty = true, result "1" or "")
// ---------------------------------------------------------------------------

QString TitleFormatter::fnNot(const QStringList &a)  { return (a.isEmpty() || a[0].isEmpty()) ? "1" : ""; }
QString TitleFormatter::fnAnd(const QStringList &a)
{
    for (const QString &s : a) if (s.isEmpty()) return "";
    return "1";
}
QString TitleFormatter::fnOr(const QStringList &a)
{
    for (const QString &s : a) if (!s.isEmpty()) return "1";
    return "";
}
QString TitleFormatter::fnXor(const QStringList &a)
{
    int count = 0;
    for (const QString &s : a) if (!s.isEmpty()) count++;
    return (count % 2 == 1) ? "1" : "";
}

// ---------------------------------------------------------------------------
// Prefix helpers
// ---------------------------------------------------------------------------

static const QStringList kDefaultPrefixes = {"A", "An", "The"};

QString TitleFormatter::fnFixPrefix(const QStringList &a, bool move)
{
    if (a.isEmpty()) return "";
    QString str = a[0];
    QStringList prefixes = a.size() >= 2
                               ? QStringList(a.mid(1))
                               : kDefaultPrefixes;

    for (const QString &p : prefixes) {
        QString pfx = p + " ";
        if (str.startsWith(pfx, Qt::CaseInsensitive)) {
            QString rest = str.mid(pfx.length());
            return move ? rest + ", " + str.left(pfx.length()).trimmed()
                        : rest;
        }
    }
    return str;
}

// ---------------------------------------------------------------------------
// Progress bar
// ---------------------------------------------------------------------------

QString TitleFormatter::fnProgress(const QStringList &a)
{
    // $progress(pos, range, len, charFull, charEmpty)
    if (a.size() < 5) return "";
    long long pos   = a[0].toLongLong();
    long long range = a[1].toLongLong();
    int len         = a[2].toInt();
    QString full    = a[3];
    QString empty_  = a[4];
    if (range <= 0 || len <= 0) return "";
    int filled = (int)qBound(0LL, pos * len / range, (long long)len);
    QString out;
    for (int i = 0; i < len; ++i)
        out += (i < filled) ? full : empty_;
    return out;
}

QString TitleFormatter::fnStrchr(const QStringList &a)
{
    // $strchr(str, char) — position (1-based) of first occurrence of char, "" if not found
    if (a.size() < 2 || a[1].isEmpty()) return "";
    int idx = a[0].indexOf(a[1][0]);
    return idx >= 0 ? QString::number(idx + 1) : "";
}

QString TitleFormatter::fnStrrchr(const QStringList &a)
{
    // $strrchr(str, char) — position (1-based) of LAST occurrence of char, "" if not found
    if (a.size() < 2 || a[1].isEmpty()) return "";
    int idx = a[0].lastIndexOf(a[1][0]);
    return idx >= 0 ? QString::number(idx + 1) : "";
}
