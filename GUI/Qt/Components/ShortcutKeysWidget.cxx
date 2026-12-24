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
const int ROW_HEIGHT = 20;
const int PADDING = 6;
const int MOUSE_ICON = 15;
const int GAP_ALTERNATIVE = 5, GAP_SEQUENCE = 6, GAP_MOUSE = 3, GAP_SYMBOL = 1;
} // namespace

ShortcutKeysWidget::ShortcutKeysWidget(QWidget *parent)
  : QWidget(parent)
{
  // The widget fills its cell in the layout, so that the shading of a row
  // has no gaps in it
  setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);

  // Colors that will do until the owner sets its own
  QPalette pal = this->palette();
  m_Colors.text = pal.color(QPalette::WindowText);
  m_Colors.faint = pal.color(QPalette::PlaceholderText);
  m_Colors.shade = pal.color(QPalette::AlternateBase);
}

void
ShortcutKeysWidget::setShaded(bool shaded)
{
  m_Shaded = shaded;
  update();
}


void
ShortcutKeysWidget::setKeys(const QString &keys)
{
  if (m_Keys == keys)
    return;

  m_Keys = keys;
  emit keysChanged();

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

  for (const QKeySequence &ks : std::as_const(found))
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
  for (const QKeySequence &ks : std::as_const(seqs))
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
  for (const QKeySequence &ks : std::as_const(seqs))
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
      last.text = tr("PgUp/PgDn");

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
      return Token{ KEY, tr("PgUp") };
    case Qt::Key_PageDown:
      return Token{ KEY, tr("PgDn") };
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
  // (elsewhere) or not (on the Mac). Keys pressed in sequence are separated
  // by a space, as is the convention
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
        result += " ";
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

QFont
ShortcutKeysWidget::TokenFont(TokenKind kind) const
{
  // Keys are a little heavier than the text next to them. The Mac symbols
  // are small for their point size, so they are drawn a size larger
  QFont font = this->font();
  font.setPixelSize(kind == SYMBOL ? 13 : 12);
  font.setWeight(kind == MOUSE ? QFont::Normal : QFont::Medium);
  return font;
}

int
ShortcutKeysWidget::TokenGap(int index) const
{
  // The space left before a token. Keys held together are drawn with no
  // space between them, like text
  if (index == 0)
    return 0;

  TokenKind kind = m_Tokens[index].kind, before = m_Tokens[index - 1].kind;
  if (kind == OR || before == OR)
    return GAP_ALTERNATIVE;
  if (kind == THEN)
    return 0;
  if (before == THEN)
    return GAP_SEQUENCE;
  if (kind == MOUSE)
    return GAP_MOUSE;
  if (kind == SYMBOL && before == SYMBOL)
    return GAP_SYMBOL;
  return 0;
}

int
ShortcutKeysWidget::TokenWidth(const Token &token) const
{
  // Nothing is drawn between keys pressed in sequence, just a space
  if (token.kind == THEN)
    return 0;

  QFontMetrics fm(TokenFont(token.kind));
  int          w = fm.horizontalAdvance(token.text);
  return token.kind == MOUSE ? MOUSE_ICON + GAP_MOUSE + w : w;
}

QSize
ShortcutKeysWidget::sizeHint() const
{
  // The widgets are also given a minimum size in the .ui file. That is so
  // that they can be seen in Designer, where this function is not called
  int w = 2 * PADDING;
  for (int i = 0; i < m_Tokens.size(); i++)
    w += TokenGap(i) + TokenWidth(m_Tokens[i]);
  return QSize(w, ROW_HEIGHT);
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

  if (m_Shaded)
    p.fillRect(this->rect(), m_Colors.shade);

  // The keys are drawn as plain text, from the left
  qreal x = PADDING;
  for (int i = 0; i < m_Tokens.size(); i++)
  {
    const Token &t = m_Tokens[i];
    int          w = TokenWidth(t);
    x += TokenGap(i);
    QRectF r(x, 0, w, height());
    p.setFont(TokenFont(t.kind));

    if (t.kind == MOUSE)
    {
      // A mouse action is an icon of the button and a word
      DrawMouseIcon(p, QRectF(x, (height() - MOUSE_ICON) / 2.0, MOUSE_ICON, MOUSE_ICON), t.icon);
      r.setLeft(x + MOUSE_ICON + GAP_MOUSE);
    }

    if (t.kind != THEN)
    {
      p.setPen(t.kind == OR ? m_Colors.faint : m_Colors.text);
      p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, t.text);
    }

    x += w;
  }
}
