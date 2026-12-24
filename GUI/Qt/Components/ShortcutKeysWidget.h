#ifndef SHORTCUTKEYSWIDGET_H
#define SHORTCUTKEYSWIDGET_H

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

class QKeySequence;
class QPainter;
class QRectF;

/** Colors used to draw the keys, set by the window that owns the widget */
struct ShortcutKeysColors
{
  QColor text, faint, shade;
};

/**
  A widget that draws a keyboard or mouse shortcut, the way they are shown in
  the shortcuts window (Help > Keyboard Shortcuts, #327). The keys are drawn
  as plain text, with the symbols of the platform, and mouse actions as an
  icon of the button and a word.

  What to draw is given by the "keys" property, which is meant to be set in
  Designer. It is a short string in the following notation:

    {actionOpenMain}          the shortcut of an action (or a button) with
                              this object name in the main window
    {SliceViewPanel.actionUndo}   same, for an action that belongs to the
                              first widget of the given class
    {name*}                   all shortcuts of the action, not just the first
    {name#2}                  the second shortcut of the action
    {a|b|c}                   shortcuts of several actions that only differ
                              in the last key, drawn as one, e.g., Ctrl+K I/E
    Ctrl+Shift+Click          keys written by hand, with Qt's names for the
                              modifiers. Click, LDrag, RDrag, MDrag and Wheel
                              are mouse actions, drawn with an icon
    Ctrl+K B                  a space means the keys are pressed in sequence
    A / B                     a slash with spaces around it separates
                              alternatives, each can be any of the above

  References are preferred to keys written by hand, because they show the
  keys of the platform we are running on, and can't go stale when a shortcut
  is changed in a .ui file. Keys written by hand are for things that are not
  actions, like the arrow keys and the mouse.

  The widget can't look up actions by itself. The owner should call
  Resolve() with the widget where the search starts (the main window), and
  hide the row if it returns false.
  */
class ShortcutKeysWidget : public QWidget
{
  Q_OBJECT
  Q_PROPERTY(QString keys READ keys WRITE setKeys NOTIFY keysChanged)

public:
  explicit ShortcutKeysWidget(QWidget *parent = nullptr);

  QString keys() const { return m_Keys; }
  void setKeys(const QString &keys);

  /**
    Work out what to draw. Actions are searched for in source, which may be
    null if the keys have no references. Returns false if a reference could
    not be found or has no shortcut, in which case the widget draws nothing
    and the references are added to the list passed in.
    */
  bool Resolve(QWidget *source, QStringList *unresolved = nullptr);

  /** The shortcut as plain text, e.g., "Ctrl+K I/E" or "Alt+left drag" */
  QString text() const;

  void SetColors(const ShortcutKeysColors &colors);

  /** Whether the widget is on a shaded row, in which case it is filled */
  bool isShaded() const { return m_Shaded; }
  void setShaded(bool shaded);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

signals:
  void keysChanged();

protected:
  void paintEvent(QPaintEvent *) override;

private:
  enum TokenKind { KEY, SYMBOL, MOUSE, PLUS, OR, THEN };
  enum MouseIcon { NO_ICON, LEFT, RIGHT, MIDDLE, WHEEL };

  struct Token
  {
    TokenKind kind;
    QString text;
    MouseIcon icon = NO_ICON;
  };
  typedef QList<Token> TokenList;

  // Parsing the notation
  bool ParseAlternative(const QString &alt, QWidget *source, TokenList &out) const;
  bool ParseReference(const QString &body, QWidget *source, TokenList &out) const;
  void ParseLiteral(const QString &alt, TokenList &out) const;
  static QList<QKeySequence> FindShortcuts(QWidget *source, const QString &name);

  // Making tokens out of Qt keys
  static bool UseMacSymbols();
  static Token KeyToken(int key);
  static Token MouseToken(const QString &name);
  static void AppendCombination(TokenList &out, Qt::KeyboardModifiers mods, const Token &last);
  static void AppendSequence(TokenList &out, const QKeySequence &ks);

  // Drawing
  QFont TokenFont(TokenKind kind) const;
  int TokenGap(int index) const;
  int TokenWidth(const Token &token) const;
  void DrawMouseIcon(QPainter &p, const QRectF &box, MouseIcon icon) const;

  QString m_Keys;
  TokenList m_Tokens;
  ShortcutKeysColors m_Colors;
  bool m_Shaded = false;
};

#endif // SHORTCUTKEYSWIDGET_H
