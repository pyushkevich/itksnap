#include "ShortcutKeysWidget.h"

#include <QAbstractButton>
#include <QAction>
#include <QCoreApplication>
#include <QFontDatabase>
#include <QHash>
#include <QKeySequence>
#include <QPainter>
#include <QPainterPath>

namespace
{
// Sizes of the things we draw, in pixels
const int KEY_HEIGHT = 22;
const int KEY_MIN_WIDTH = 22;
const int KEY_PADDING = 6;
const int TOKEN_GAP = 4;
const int PILL_ICON = 18;
const int PILL_PAD_LEFT = 5, PILL_PAD_RIGHT = 9, PILL_ICON_GAP = 5;
const int THEN_PADDING = 2;
} // namespace

ShortcutKeysWidget::ShortcutKeysWidget(QWidget *parent)
  : QWidget(parent)
{
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

  // Colors that will do until the owner sets its own
  QPalette pal = this->palette();
  m_Colors.text = pal.color(QPalette::WindowText);
  m_Colors.faint = pal.color(QPalette::PlaceholderText);
  m_Colors.accent = pal.color(QPalette::Highlight);
  m_Colors.keyFill = pal.color(QPalette::Button);
  m_Colors.keyBorder = pal.color(QPalette::Mid);
  m_Colors.keyText = pal.color(QPalette::ButtonText);
  m_Colors.pillBorder = pal.color(QPalette::Mid);
}

void
ShortcutKeysWidget::setKeys(const QString &keys)
{
  m_Keys = keys;

  // Keys without references can be shown right away
  if (!keys.contains('{'))
    Resolve(nullptr);
}

void
ShortcutKeysWidget::SetColors(const ShortcutKeysColors &colors)
{
  m_Colors = colors;
  update();
}

bool
ShortcutKeysWidget::Resolve(QWidget *source, QStringList *unresolved)
{
  m_Tokens.clear();

  bool              ok = true;
  const QStringList alts = m_Keys.split(" / ", Qt::SkipEmptyParts);
  for (int i = 0; i < alts.size() && ok; i++)
  {
    if (i > 0)
      m_Tokens << Token{ OR, "/" };
    ok = ParseAlternative(alts[i].trimmed(), source, m_Tokens);
  }

  if (!ok)
  {
    m_Tokens.clear();
    if (unresolved)
      unresolved->append(m_Keys);
  }

  setAccessibleName(text());
  updateGeometry();
  update();
  return ok && !m_Tokens.isEmpty();
}

bool
ShortcutKeysWidget::ParseAlternative(const QString &alt, QWidget *source, TokenList &out) const
{
  if (alt.startsWith('{') && alt.endsWith('}'))
    return ParseReference(alt.mid(1, alt.size() - 2), source, out);

  ParseLiteral(alt, out);
  return true;
}

QList<QKeySequence>
ShortcutKeysWidget::FindShortcuts(QWidget *source, const QString &name)
{
  QList<QKeySequence> result;
  if (!source)
    return result;

  // The name may start with the class of the widget that owns the action.
  // This is needed because some names are used more than once, e.g., the
  // main window and the slice views both have an actionUndo
  QObject *scope = source;
  QString  object = name;
  int      dot = name.indexOf('.');
  if (dot >= 0)
  {
    QByteArray owner = name.left(dot).toLatin1();
    object = name.mid(dot + 1);
    scope = nullptr;
    for (QWidget *w : source->findChildren<QWidget *>())
      if (w->inherits(owner.constData()))
      {
        scope = w;
        break;
      }
    if (!scope)
      return result;
  }

  // Actions made by setupUi are direct children, so look there first
  QObject *obj = scope->findChild<QObject *>(object, Qt::FindDirectChildrenOnly);
  if (!obj)
    obj = scope->findChild<QObject *>(object);

  QList<QKeySequence> found;
  if (QAction *action = qobject_cast<QAction *>(obj))
    found = action->shortcuts();
  else if (QAbstractButton *button = qobject_cast<QAbstractButton *>(obj))
    found << button->shortcut();

  for (const QKeySequence &ks : found)
    if (!ks.isEmpty() && !result.contains(ks))
      result << ks;

  return result;
}

bool
ShortcutKeysWidget::ParseReference(const QString &body, QWidget *source, TokenList &out) const
{
  const QStringList names = body.split('|', Qt::SkipEmptyParts);
  if (names.isEmpty())
    return false;

  // A single action: its first shortcut, all of them, or the one asked for
  if (names.size() == 1)
  {
    QString name = names.first();
    bool    all = name.endsWith('*');
    int     index = 0;
    int     hash = name.indexOf('#');
    if (all)
      name.chop(1);
    else if (hash >= 0)
    {
      index = name.mid(hash + 1).toInt() - 1;
      name = name.left(hash);
    }

    QList<QKeySequence> seqs = FindShortcuts(source, name);
    if (index < 0 || index >= seqs.size())
      return false;

    if (!all)
      seqs = { seqs[index] };

    for (int i = 0; i < seqs.size(); i++)
    {
      if (i > 0)
        out << Token{ OR, "/" };
      AppendSequence(out, seqs[i]);
    }
    return true;
  }

  // Several actions, we take the first shortcut of each
  QList<QKeySequence> seqs;
  for (const QString &name : names)
  {
    QList<QKeySequence> s = FindShortcuts(source, name);
    if (s.isEmpty())
      return false;
    seqs << s.first();
  }

  // They can be drawn as one if they are the same up to the last key
  const QKeySequence &first = seqs.first();
  int                 n = first.count();
  bool                merge = true;
  for (const QKeySequence &ks : seqs)
  {
    if (ks.count() != n)
      merge = false;
    for (int i = 0; merge && i < n - 1; i++)
      if (ks[i] != first[i])
        merge = false;
    if (merge && ks[n - 1].keyboardModifiers() != first[n - 1].keyboardModifiers())
      merge = false;
  }

  if (!merge)
  {
    // Otherwise they are shown as alternatives
    for (int i = 0; i < seqs.size(); i++)
    {
      if (i > 0)
        out << Token{ OR, "/" };
      AppendSequence(out, seqs[i]);
    }
    return true;
  }

  for (int i = 0; i < n - 1; i++)
  {
    AppendCombination(out, first[i].keyboardModifiers(), KeyToken(first[i].key()));
    out << Token{ THEN, QString() };
  }

  QStringList last;
  for (const QKeySequence &ks : seqs)
    last << KeyToken(ks[n - 1].key()).text;
  AppendCombination(out, first[n - 1].keyboardModifiers(), Token{ KEY, last.join('/') });
  return true;
}

void
ShortcutKeysWidget::ParseLiteral(const QString &alt, TokenList &out) const
{
  static const QHash<QString, Qt::KeyboardModifier> modifiers = {
    { "Ctrl", Qt::ControlModifier },
    { "Shift", Qt::ShiftModifier },
    { "Alt", Qt::AltModifier },
    { "Meta", Qt::MetaModifier }
  };

  static const QHash<QString, int> named_keys = {
    { "Plus", Qt::Key_Plus },       { "Minus", Qt::Key_Minus },   { "Return", Qt::Key_Return },
    { "Backspace", Qt::Key_Backspace }, { "Esc", Qt::Key_Escape }, { "Space", Qt::Key_Space },
    { "PgUp", Qt::Key_PageUp },     { "PgDn", Qt::Key_PageDown }, { "Left", Qt::Key_Left },
    { "Right", Qt::Key_Right },     { "Up", Qt::Key_Up },         { "Down", Qt::Key_Down }
  };

  // Keys pressed in sequence are separated by spaces
  const QStringList steps = alt.split(' ', Qt::SkipEmptyParts);
  for (int i = 0; i < steps.size(); i++)
  {
    if (i > 0)
      out << Token{ THEN, QString() };

    // Keys held together are joined by plus signs. All but the last are
    // modifiers, and the last may be one too ("hold Shift")
    QStringList           parts = steps[i].split('+', Qt::SkipEmptyParts);
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    while (!parts.isEmpty() && modifiers.contains(parts.first()))
      mods |= modifiers[parts.takeFirst()];

    QString name = parts.join('+');
    Token   last{ KEY, name };
    if (name.isEmpty())
      last.text = QString();
    else if (MouseToken(name).kind == MOUSE)
      last = MouseToken(name);
    else if (named_keys.contains(name))
      last = KeyToken(named_keys[name]);
    else if (name == "Arrows")
      last.text = QString::fromUtf8("\u2190 \u2192 \u2191 \u2193");
    else if (name == "PgUp/PgDn")
      last.text = tr("Page Up/Down");

    AppendCombination(out, mods, last);
  }
}

bool
ShortcutKeysWidget::UseMacSymbols()
{
#ifdef Q_OS_MACOS
  return true;
#else
  return false;
#endif
}

ShortcutKeysWidget::Token
ShortcutKeysWidget::KeyToken(int key)
{
  bool mac = UseMacSymbols();
  switch (key)
  {
    case Qt::Key_Return:
    case Qt::Key_Enter:
      return mac ? Token{ SYMBOL, QString(QChar(0x21A9)) } : Token{ KEY, tr("Enter") };
    case Qt::Key_Backspace:
      return mac ? Token{ SYMBOL, QString(QChar(0x232B)) } : Token{ KEY, tr("Backspace") };
    case Qt::Key_Escape:
      return Token{ KEY, mac ? QString("esc") : tr("Esc") };
    case Qt::Key_PageUp:
      return Token{ KEY, tr("Page Up") };
    case Qt::Key_PageDown:
      return Token{ KEY, tr("Page Down") };
    case Qt::Key_Space:
      return Token{ KEY, tr("Space") };
    case Qt::Key_Left:
      return Token{ KEY, QString(QChar(0x2190)) };
    case Qt::Key_Right:
      return Token{ KEY, QString(QChar(0x2192)) };
    case Qt::Key_Up:
      return Token{ KEY, QString(QChar(0x2191)) };
    case Qt::Key_Down:
      return Token{ KEY, QString(QChar(0x2193)) };
    case Qt::Key_Minus:
      return Token{ KEY, QString(QChar(0x2212)) };
    default:
      return Token{ KEY, QKeySequence(key).toString(QKeySequence::NativeText) };
  }
}

ShortcutKeysWidget::Token
ShortcutKeysWidget::MouseToken(const QString &name)
{
  if (name == "LDrag")
    return Token{ MOUSE, tr("drag"), LEFT };
  if (name == "RDrag")
    return Token{ MOUSE, tr("drag"), RIGHT };
  if (name == "MDrag")
    return Token{ MOUSE, tr("drag"), MIDDLE };
  if (name == "Click")
    return Token{ MOUSE, tr("click"), LEFT };
  if (name == "Wheel")
    return Token{ MOUSE, tr("scroll"), WHEEL };
  return Token{ KEY, name };
}

void
ShortcutKeysWidget::AppendCombination(TokenList &out, Qt::KeyboardModifiers mods, const Token &last)
{
  // On the Mac the modifiers are symbols placed side by side, in the order
  // used in the menus. Remember that Qt calls the Command key Ctrl and the
  // Control key Meta. Elsewhere they are words joined by plus signs
  bool mac = UseMacSymbols();
  struct Mod
  {
    Qt::KeyboardModifier mod;
    ushort               symbol;
    const char          *name;
  };
  static const Mod all_mods[] = { { Qt::MetaModifier, 0x2303, QT_TRANSLATE_NOOP("QShortcut", "Meta") },
                                  { Qt::ControlModifier, 0x2318, QT_TRANSLATE_NOOP("QShortcut", "Ctrl") },
                                  { Qt::AltModifier, 0x2325, QT_TRANSLATE_NOOP("QShortcut", "Alt") },
                                  { Qt::ShiftModifier, 0x21E7, QT_TRANSLATE_NOOP("QShortcut", "Shift") } };

  // The Mac order is Control, Option, Shift, Command
  static const int mac_order[] = { 0, 2, 3, 1 }, pc_order[] = { 0, 1, 2, 3 };

  TokenList items;
  for (int i = 0; i < 4; i++)
  {
    const Mod &m = all_mods[mac ? mac_order[i] : pc_order[i]];
    if (mods & m.mod)
      items << (mac ? Token{ SYMBOL, QString(QChar(m.symbol)) }
                    : Token{ KEY, QCoreApplication::translate("QShortcut", m.name) });
  }
  if (!last.text.isEmpty())
    items << last;

  for (int i = 0; i < items.size(); i++)
  {
    if (i > 0 && !mac)
      out << Token{ PLUS, "+" };
    out << items[i];
  }
}

void
ShortcutKeysWidget::AppendSequence(TokenList &out, const QKeySequence &ks)
{
  for (int i = 0; i < ks.count(); i++)
  {
    if (i > 0)
      out << Token{ THEN, QString() };
    AppendCombination(out, ks[i].keyboardModifiers() & ~Qt::KeypadModifier, KeyToken(ks[i].key()));
  }
}

QString
ShortcutKeysWidget::text() const
{
  // Keys held together get a plus sign between them, whether one is drawn
  // (elsewhere) or not (on the Mac)
  QString result;
  bool    in_combination = false;
  for (const Token &t : m_Tokens)
  {
    switch (t.kind)
    {
      case PLUS:
        break;
      case OR:
        result += " / ";
        in_combination = false;
        break;
      case THEN:
        result += ", ";
        in_combination = false;
        break;
      default:
        if (in_combination)
          result += "+";
        if (t.icon == LEFT)
          result += tr("left %1").arg(t.text);
        else if (t.icon == RIGHT)
          result += tr("right %1").arg(t.text);
        else if (t.icon == MIDDLE)
          result += tr("middle %1").arg(t.text);
        else
          result += t.text;
        in_combination = true;
        break;
    }
  }
  return result;
}

QString
ShortcutKeysWidget::ThenWord() const
{
  return tr("then").toUpper();
}

QFont
ShortcutKeysWidget::TokenFont(TokenKind kind) const
{
  QFont base = this->font();
  QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  switch (kind)
  {
    case KEY:
      mono.setPixelSize(12);
      mono.setWeight(QFont::DemiBold);
      return mono;
    case SYMBOL:
      base.setPixelSize(14);
      base.setWeight(QFont::Medium);
      return base;
    case MOUSE:
      base.setPixelSize(12);
      base.setWeight(QFont::Medium);
      return base;
    case PLUS:
    case OR:
      mono.setPixelSize(11);
      return mono;
    case THEN:
    default:
      base.setPixelSize(10);
      base.setWeight(QFont::DemiBold);
      base.setLetterSpacing(QFont::PercentageSpacing, 106);
      return base;
  }
}

int
ShortcutKeysWidget::TokenWidth(const Token &token) const
{
  QFontMetrics fm(TokenFont(token.kind));
  switch (token.kind)
  {
    case KEY:
    case SYMBOL:
      return qMax(KEY_MIN_WIDTH, fm.horizontalAdvance(token.text) + 2 * KEY_PADDING);
    case MOUSE:
      return PILL_PAD_LEFT + PILL_ICON + PILL_ICON_GAP + fm.horizontalAdvance(token.text) + PILL_PAD_RIGHT;
    case THEN:
      return fm.horizontalAdvance(ThenWord()) + 2 * THEN_PADDING;
    default:
      return fm.horizontalAdvance(token.text);
  }
}

QSize
ShortcutKeysWidget::sizeHint() const
{
  int w = 0;
  for (const Token &t : m_Tokens)
    w += TokenWidth(t);
  if (m_Tokens.size() > 1)
    w += TOKEN_GAP * (m_Tokens.size() - 1);
  return QSize(w, KEY_HEIGHT);
}

QSize
ShortcutKeysWidget::minimumSizeHint() const
{
  return sizeHint();
}

void
ShortcutKeysWidget::DrawMouseIcon(QPainter &p, const QRectF &box, MouseIcon icon) const
{
  // The icons are drawn on a 16 x 16 grid: a mouse body with a line across,
  // and the button (or wheel) that is meant filled in
  p.save();
  p.translate(box.topLeft());
  p.scale(box.width() / 16.0, box.height() / 16.0);

  QPen pen(m_Colors.text, 1.25);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(QRectF(3.1, 1.1, 9.8, 13.8), 4.9, 4.9);
  p.drawLine(QPointF(3.1, 8), QPointF(12.9, 8));

  QPainterPath fill;
  QRectF       arc(3.1, 1.1, 9.8, 9.8);
  switch (icon)
  {
    case LEFT:
    case RIGHT:
      p.drawLine(QPointF(8, 1.1), QPointF(8, 8));
      fill.moveTo(8, 1.1);
      fill.arcTo(arc, 90, icon == LEFT ? 90 : -90);
      fill.lineTo(icon == LEFT ? 3.1 : 12.9, 8);
      fill.lineTo(8, 8);
      fill.closeSubpath();
      break;
    case MIDDLE:
      fill.addRoundedRect(QRectF(6.5, 2.9, 3, 4.2), 1.5, 1.5);
      break;
    case WHEEL:
      // An arrow pointing up and down
      fill.addPolygon(QPolygonF({ { 8, 2.3 }, { 10, 4.4 }, { 8.6, 4.4 }, { 8.6, 5.2 }, { 10, 5.2 },
                                  { 8, 7.3 }, { 6, 5.2 },  { 7.4, 5.2 }, { 7.4, 4.4 }, { 6, 4.4 } }));
      fill.closeSubpath();
      break;
    default:
      break;
  }

  p.setPen(Qt::NoPen);
  p.setBrush(m_Colors.text);
  p.drawPath(fill);
  p.restore();
}

void
ShortcutKeysWidget::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);

  qreal x = 0;
  qreal y = (height() - KEY_HEIGHT) / 2.0;
  for (const Token &t : m_Tokens)
  {
    int    w = TokenWidth(t);
    QRectF r(x, y, w, KEY_HEIGHT);
    p.setFont(TokenFont(t.kind));

    switch (t.kind)
    {
      case KEY:
      case SYMBOL:
      {
        // A keycap is a rounded box with a thicker bottom edge
        p.setPen(Qt::NoPen);
        p.setBrush(m_Colors.keyBorder);
        p.drawRoundedRect(r, 5, 5);
        p.setBrush(m_Colors.keyFill);
        p.drawRoundedRect(r.adjusted(1, 1, -1, -2), 4, 4);
        p.setPen(m_Colors.keyText);
        p.drawText(r.adjusted(0, 0, 0, -1), Qt::AlignCenter, t.text);
        break;
      }
      case MOUSE:
      {
        // A mouse action is a pill with an icon and a word
        p.setPen(QPen(m_Colors.pillBorder, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), KEY_HEIGHT / 2.0 - 0.5, KEY_HEIGHT / 2.0 - 0.5);
        DrawMouseIcon(p, QRectF(x + PILL_PAD_LEFT, y + (KEY_HEIGHT - PILL_ICON) / 2.0, PILL_ICON, PILL_ICON),
                      t.icon);
        p.setPen(m_Colors.text);
        p.drawText(r.adjusted(PILL_PAD_LEFT + PILL_ICON + PILL_ICON_GAP, 0, -PILL_PAD_RIGHT, 0),
                   Qt::AlignCenter,
                   t.text);
        break;
      }
      case THEN:
        p.setPen(m_Colors.accent);
        p.drawText(r, Qt::AlignCenter, ThenWord());
        break;
      default:
        p.setPen(m_Colors.faint);
        p.drawText(r, Qt::AlignCenter, t.text);
        break;
    }

    x += w + TOKEN_GAP;
  }
}
