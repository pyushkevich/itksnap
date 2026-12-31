#include "DLSObjectChoicePopup.h"
#include "MainImageWindow.h"
#include "SliceViewPanel.h"
#include "GlobalUIModel.h"
#include "GenericSliceModel.h"
#include "ui_DLSObjectChoicePopup.h"
#include <QPushButton>
#include <QScreen>
#include <algorithm>
#include <limits>

DLSObjectChoicePopup::DLSObjectChoicePopup(QWidget *parent, bool lasso)
  : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint), ui(new Ui::DLSObjectChoicePopup)
{
  // A modal dialog without a frame, rather than a Qt::Popup, which closes
  // (cancels) whenever the application loses focus. A click elsewhere in the
  // application does nothing; Esc cancels. The short version has the question
  // and the buttons, with "?" for the details. None of the buttons is the
  // default, so that Enter doesn't answer for the user
  ui->setupUi(this);

  // The buttons say which key does what. The key's name is put into the text
  // from the shortcut itself, so that a translation can't name a different
  // key than the one that works. Esc is handled by the dialog (it rejects).
  // The shortcuts are set here rather than in the .ui file, and after the
  // text, since setText() replaces a button's shortcut with the text's
  // mnemonic, which is none
  QKeySequence keyAdd(Qt::Key_A), keyNew(Qt::Key_N), keyCancel(Qt::Key_Escape);
  auto keyName = [](const QKeySequence &key) { return key.toString(QKeySequence::PortableText); };
  ui->btnAdd->setText(ui->btnAdd->text().arg(keyName(keyAdd)));
  ui->btnNew->setText(ui->btnNew->text().arg(keyName(keyNew)));
  ui->btnCancel->setText(ui->btnCancel->text().arg(keyName(keyCancel)));
  ui->btnAdd->setShortcut(keyAdd);
  ui->btnNew->setShortcut(keyNew);
  ui->btnHelp->setFixedWidth(ui->btnHelp->sizeHint().height());

  connect(ui->btnAdd, &QPushButton::clicked, this, [this]() {
    m_Choice = DLSObjectChoiceDelegate::ADD;
    accept();
  });
  connect(ui->btnNew, &QPushButton::clicked, this, [this]() {
    m_Choice = DLSObjectChoiceDelegate::NEW;
    accept();
  });
  connect(ui->btnCancel, &QPushButton::clicked, this, &QDialog::reject);

  // The long version adds the explanation of both choices and a tip, which is
  // about Shift+click for the brush and about Shift when accepting the polygon
  // for the lasso. It goes under the buttons, so that they don't move when
  // it's shown. It stays open (or closed) for the rest of the session, since
  // a user who wanted it once probably still finds it useful
  ui->lblTipBrush->setVisible(!lasso);
  ui->lblTipLasso->setVisible(lasso);
  connect(ui->btnHelp, &QPushButton::toggled, this, &DLSObjectChoicePopup::ShowDetails);
  ui->btnHelp->setChecked(m_DetailsShown);
  ui->wgtDetails->setVisible(m_DetailsShown);

  // The width follows the text, so that translations fit: wide enough for
  // the buttons, with a little room to spare, and the title on one line, but
  // not so wide that the text gets hard to read (the title wraps then). The
  // buttons never wrap, so they always fit
  QMargins m = ui->layoutMain->contentsMargins();
  int w_title = QFontMetrics(ui->lblTitle->font()).horizontalAdvance(ui->lblTitle->text());
  int w_buttons = ui->layoutButtons->sizeHint().width() + this->fontMetrics().averageCharWidth() * 6;
  int w_max = this->fontMetrics().averageCharWidth() * 80;
  int w = std::max(std::min(w_title, w_max), w_buttons);
  this->setFixedWidth(w + m.left() + m.right());
  this->FitHeight();
}

DLSObjectChoicePopup::~DLSObjectChoicePopup()
{
  delete ui;
}

bool DLSObjectChoicePopup::m_DetailsShown = false;

void
DLSObjectChoicePopup::FitHeight()
{
  // The labels wrap, so their height depends on the width. adjustSize() goes
  // by the size hints instead, which leaves gaps between the labels, so ask
  // the layout how tall it needs to be at our width
  this->layout()->activate();
  int h = this->layout()->hasHeightForWidth() ? this->layout()->heightForWidth(this->width())
                                              : this->sizeHint().height();
  this->setFixedHeight(h);
}

void
DLSObjectChoicePopup::ShowDetails(bool show)
{
  m_DetailsShown = show;
  ui->wgtDetails->setVisible(show);
  this->FitHeight();

  // The popup stays where it is, unless it no longer fits in the window or
  // now covers the point
  QRect r(this->pos(), this->size());
  if (m_Placed && (!m_Bounds.contains(r) || r.contains(m_Where)))
    this->PlaceNear(m_Where, m_Avoid, m_Bounds);
}

void
DLSObjectChoicePopup::PlaceNear(const QPoint &where, const std::vector<QRect> &avoid, const QRect &bounds)
{
  // The four corners next to the point, kept within the bounds if the popup
  // fits in them
  m_Where = where;
  m_Avoid = avoid;
  m_Bounds = bounds;
  m_Placed = true;

  QSize sz = this->sizeHint().expandedTo(this->size());
  int w = sz.width(), h = sz.height(), gap = 14;
  auto clamp = [&](int x, int y) {
    if (bounds.width() >= w)
      x = std::max(bounds.left() + 8, std::min(x, bounds.right() - w - 8));
    if (bounds.height() >= h)
      y = std::max(bounds.top() + 8, std::min(y, bounds.bottom() - h - 8));
    return QPoint(x, y);
  };
  QPoint spots[] = { clamp(where.x() + gap, where.y() + gap),
                     clamp(where.x() - w - gap, where.y() + gap),
                     clamp(where.x() + gap, where.y() - h - gap),
                     clamp(where.x() - w - gap, where.y() - h - gap) };

  // The one that covers the least of what the user is looking at. Keeping it
  // within the bounds may push it over the point itself, which is worst
  auto overlap = [&](const QPoint &p) {
    QRect popup(p, sz);
    if (popup.contains(where))
      return std::numeric_limits<int>::max();
    int area = 0;
    for (const QRect &a : avoid)
    {
      QRect r = popup.intersected(a);
      area += r.isEmpty() ? 0 : r.width() * r.height();
    }
    return area;
  };
  QPoint best = spots[0];
  for (const QPoint &p : spots)
    if (overlap(p) < overlap(best))
      best = p;
  this->move(best);
}

void
DLSObjectChoicePopup::PlaceNearInteraction(MainImageWindow *window, const DLSInteractionModel::Interaction &it)
{
  // The slice view the interaction was made in
  SliceViewPanel    *panel = window->GetSlicePanel(it.view);
  QWidget           *canvas = panel->findChild<QWidget *>("sliceViewCanvas");
  GenericSliceModel *sm = window->GetModel()->GetSliceModel(it.view);
  if (!canvas)
    canvas = panel;

  // Image coordinates to global screen coordinates. Window coordinates are
  // in physical pixels from the bottom left of the (first) viewport
  const auto &vp = sm->GetViewportLayout().vpList.front();
  double      dpr = canvas->devicePixelRatioF();
  auto        toGlobal = [&](const Vector3d &xImage) {
    Vector2d uv = sm->MapSliceToWindow(sm->MapImageToSlice(xImage));
    QPointF  local((vp.pos[0] + uv[0]) / dpr, canvas->height() - (vp.pos[1] + uv[1]) / dpr);
    return canvas->mapToGlobal(local.toPoint());
  };

  // The box of a mask in this view
  auto box = [&](const DLSMask &mask) {
    QRect r;
    const auto &bb = mask.GetBoundingBox();
    for (unsigned int c = 0; c < 8; c++)
    {
      Vector3d corner;
      for (unsigned int d = 0; d < 3; d++)
        corner[d] = bb.GetIndex(d) + ((c >> d) & 1 ? bb.GetSize(d) : 0);
      r = r.united(QRect(toGlobal(corner), QSize(1, 1)));
    }
    return r;
  };

  // Where the interaction was made (the center of its voxel), and what the
  // popup should not cover: the selected object, which it talks about, and
  // what was drawn
  QPoint             where = toGlobal(to_double(it.prompt.point) + Vector3d(0.5));
  std::vector<QRect> avoid;
  if (const DLSMask *sel = window->GetModel()->GetDLSObjectInteractionModel()->GetSelectedMask())
    avoid.push_back(box(*sel));
  if (!it.drawing.IsEmpty())
    avoid.push_back(box(it.drawing));

  this->PlaceNear(where, avoid, window->frameGeometry());
}

DLSObjectChoiceDelegate::Choice
QtDLSObjectChoiceDelegate::AskAddOrNew(DLSObjectInteractionModel *, const DLSInteractionModel::Interaction &it)
{
  DLSObjectChoicePopup popup(m_Window, it.prompt.type == AbstractDLSBackend::Prompt::LASSO);
  popup.PlaceNearInteraction(m_Window, it);
  popup.exec();
  return popup.result() == QDialog::Accepted ? popup.GetChoice() : CANCEL;
}
