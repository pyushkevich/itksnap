#ifndef SHORTCUTSWINDOW_H
#define SHORTCUTSWINDOW_H

#include <QDialog>
#include <QStringList>

namespace Ui
{
class ShortcutsWindow;
}

/**
  The window shown by Help > Keyboard Shortcuts (#327). It is a cheat sheet of the
  keyboard and mouse shortcuts, grouped by task, on three tabs: general
  keyboard shortcuts, shortcuts of the tools, and what the mouse does in
  each tool.

  The whole sheet is laid out in ShortcutsWindow.ui. Each row is a label
  (lblSomething) and a ShortcutKeysWidget (keysSomething), whose "keys"
  property says what to show. For most rows that is the name of an action,
  and the keys are read from the action when the window is created. So they
  are the keys of the platform we are running on, and they can't go stale
  when a shortcut is changed. See ShortcutKeysWidget.h for the notation. To
  add a row, add the two widgets in Designer, there is nothing to do here.

  A row whose action can't be found is hidden, and is listed in the
  unresolvedShortcuts property, which the ShortcutsWindow test checks.

  The style sheet in the .ui file has the colors of the light theme. In dark
  mode these are replaced by their dark counterparts (see the table in the
  .cxx file), and this is done again when the application palette changes.

  The source widget is where actions are looked up, normally the main
  window. It must have all of its panels by the time the window is created.
  */
class ShortcutsWindow : public QDialog
{
  Q_OBJECT

  /** Keys that refer to actions that could not be found, for the tests */
  Q_PROPERTY(QStringList unresolvedShortcuts READ unresolvedShortcuts CONSTANT)

  /** All rows of the sheet as "Name: Label = Keys", for the tests */
  Q_PROPERTY(QStringList shortcutList READ shortcutList CONSTANT)

public:
  explicit ShortcutsWindow(QWidget *source, QWidget *parent = nullptr);
  ~ShortcutsWindow();

  QStringList unresolvedShortcuts() const { return m_Unresolved; }
  QStringList shortcutList() const { return m_ShortcutList; }

protected:
  bool event(QEvent *ev) override;

private:
  void ResolveShortcuts(QWidget *source);
  void ApplyTheme();
  void FitToScreen();

  Ui::ShortcutsWindow *ui;

  // The style sheet as it is in the .ui file, with the light colors
  QString m_LightStyleSheet;

  QStringList m_Unresolved, m_ShortcutList;
};

#endif // SHORTCUTSWINDOW_H
