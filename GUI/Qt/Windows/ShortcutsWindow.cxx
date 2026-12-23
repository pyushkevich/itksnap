#include "ShortcutsWindow.h"
#include "ui_ShortcutsWindow.h"

#include "SNAPCommon.h"
#include "ShortcutKeysWidget.h"

#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>

namespace
{
/**
  The colors of the window. The style sheet in the .ui file is written with
  the light colors, so that the window looks right in Designer. In dark mode
  each of them is replaced by the dark color next to it. If you add a color
  to the style sheet, add it here too, or it will stay the same in dark mode
  */
struct ThemeColor
{
  const char *name, *light, *dark;
};

const ThemeColor theme_colors[] = {
  { "accent", "#094FD1", "#4688E4" },     // section titles, THEN, open tab
  { "window", "#FFFFFF", "#15181D" },     // window background
  { "panel", "#F6F7F9", "#1A1D23" },      // mouse cards, footer
  { "line", "#DCDFE4", "#2A2F37" },       // rules and borders
  { "text", "#1D2127", "#E8EAED" },       // general text
  { "strong", "#0B0D10", "#FFFFFF" },     // heading, card titles
  { "row", "#24292F", "#DFE2E7" },        // row labels
  { "muted", "#555D68", "#AAB1BC" },      // subtitle, legend, tips, footer
  { "faint", "#636B77", "#8F97A3" },      // notes, plus and slash
  { "keyFill", "#F3F4F6", "#262B33" },    // keycaps
  { "keyBorder", "#C4C9D1", "#3A414C" },
  { "keyText", "#16191D", "#F4F5F7" },
  { "pillBorder", "#868E99", "#5D6673" }  // mouse pills
};

QColor
ThemeColorByName(const char *name, bool dark)
{
  for (const ThemeColor &c : theme_colors)
    if (QLatin1String(c.name) == QLatin1String(name))
      return QColor(dark ? c.dark : c.light);
  return QColor();
}

// Invalidate a layout and all the layouts nested in it
void
InvalidateLayout(QLayout *layout)
{
  for (int i = 0; i < layout->count(); i++)
    if (QLayout *nested = layout->itemAt(i)->layout())
      InvalidateLayout(nested);
  layout->invalidate();
}
} // namespace

ShortcutsWindow::ShortcutsWindow(QWidget *source, QWidget *parent)
  : QDialog(parent)
  , ui(new Ui::ShortcutsWindow)
{
  ui->setupUi(this);
  m_LightStyleSheet = this->styleSheet();

  // The subtitle has a placeholder for the name and version of the program
  ui->lblSubtitle->setText(ui->lblSubtitle->text().arg(SNAPSoftVersion));

  // The legend goes on the same line as the tabs. Designer has no way of
  // placing a widget there, so it is moved from the header
  ui->tabWidget->setCornerWidget(ui->legend, Qt::TopRightCorner);

  // On the Mac the modifiers are symbols placed side by side, so there is
  // no plus sign to explain
#ifdef Q_OS_MACOS
  ui->lblLegendPlusMark->hide();
  ui->lblLegendPlus->hide();
#endif

  ResolveShortcuts(source);
  ApplyTheme();
  FitToScreen();
}

ShortcutsWindow::~ShortcutsWindow()
{
  delete ui;
}

void
ShortcutsWindow::ResolveShortcuts(QWidget *source)
{
  // Each row of the sheet is a keys widget (keysSomething) and its label
  // (lblSomething). A row is hidden if its action is gone, the test will
  // catch that
  for (ShortcutKeysWidget *keys : this->findChildren<ShortcutKeysWidget *>())
  {
    QString name = keys->objectName().mid(4);
    QLabel *label = this->findChild<QLabel *>("lbl" + name);
    if (keys->Resolve(source, &m_Unresolved))
    {
      if (label)
        m_ShortcutList << QString("%1: %2 = %3").arg(name, label->text(), keys->text());
    }
    else
    {
      keys->hide();
      if (label)
        label->hide();
    }
  }
}

void
ShortcutsWindow::ApplyTheme()
{
  // Like the main window, we go by how bright the window color is
  bool dark = QGuiApplication::palette().color(QPalette::Window).valueF() < 0.5;

  // Swap the light colors in the style sheet for the dark ones. This is done
  // in one pass, since some dark colors are the same as other light colors
  QString sheet = m_LightStyleSheet;
  if (dark)
  {
    QHash<QString, QString> to_dark;
    for (const ThemeColor &c : theme_colors)
      to_dark[QString(c.light).toUpper()] = c.dark;

    QRegularExpression              rx("#[0-9A-Fa-f]{6}");
    QString                         result;
    int                             pos = 0;
    QRegularExpressionMatchIterator it = rx.globalMatch(sheet);
    while (it.hasNext())
    {
      QRegularExpressionMatch m = it.next();
      result += sheet.mid(pos, m.capturedStart() - pos);
      result += to_dark.value(m.captured().toUpper(), m.captured());
      pos = m.capturedEnd();
    }
    sheet = result + sheet.mid(pos);
  }
  this->setStyleSheet(sheet);

  // The keycaps are painted by the keys widgets, which need the colors too
  ShortcutKeysColors kc;
  kc.text = ThemeColorByName("text", dark);
  kc.faint = ThemeColorByName("faint", dark);
  kc.accent = ThemeColorByName("accent", dark);
  kc.keyFill = ThemeColorByName("keyFill", dark);
  kc.keyBorder = ThemeColorByName("keyBorder", dark);
  kc.keyText = ThemeColorByName("keyText", dark);
  kc.pillBorder = ThemeColorByName("pillBorder", dark);
  for (ShortcutKeysWidget *keys : this->findChildren<ShortcutKeysWidget *>())
    keys->SetColors(kc);
}

void
ShortcutsWindow::FitToScreen()
{
  // The tabs are in scroll areas, in case the screen is too small for the
  // sheet. A scroll area does not ask for the size of what is in it, so we
  // work out the size at which nothing needs to scroll.
  //
  // This is called from the constructor, when the widgets are not ready to
  // be measured. Qt keeps a new child widget marked as hidden until the next
  // pass of the event loop, and layouts leave hidden widgets out, so the
  // sheet would come out much too small (and the layouts would remember
  // that). So we do what Qt is about to do: show every child that was not
  // hidden on purpose. The fonts from the style sheet must be in place too
  for (QWidget *w : this->findChildren<QWidget *>())
  {
    if (!(w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide)))
      w->setVisible(true);
    w->ensurePolished();
  }

  // Layouts that have been measured with the widgets hidden must forget it
  for (QWidget *w : this->findChildren<QWidget *>())
    if (w->layout())
      InvalidateLayout(w->layout());
  InvalidateLayout(this->layout());

  // The size of the largest sheet, and the size the scroll areas ask for
  QSize sheet(0, 0), asked(0, 0);
  for (QScrollArea *area : this->findChildren<QScrollArea *>())
    if (area->widget())
    {
      sheet = sheet.expandedTo(area->widget()->sizeHint());
      asked = asked.expandedTo(area->sizeHint());
    }

  // The scroll areas are as wide as the window, so the sheet gives the
  // width. The height is that of the window, with the sheet in place of
  // what the scroll areas ask for, and a little to spare
  QSize hint = this->sizeHint();
  QSize size(qMax(hint.width(), sheet.width()),
             hint.height() + qMax(0, sheet.height() - asked.height()) + 4);

  // Leave some room for the title bar and the edges of the screen
  if (QScreen *screen = this->screen())
    size = size.boundedTo(screen->availableGeometry().size() - QSize(40, 80));

  this->resize(size);
}

bool
ShortcutsWindow::event(QEvent *ev)
{
  // Follow the system when it goes in or out of dark mode
  if (ev->type() == QEvent::ApplicationPaletteChange)
    ApplyTheme();

  return QDialog::event(ev);
}
