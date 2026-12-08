#include "DLSObjectChoicePopup.h"
#include "MainImageWindow.h"
#include "SliceViewPanel.h"
#include "GlobalUIModel.h"
#include "GenericSliceModel.h"
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QScreen>
#include <algorithm>
#include <limits>

DLSObjectChoicePopup::DLSObjectChoicePopup(QWidget *parent, bool lasso)
  : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
{
  // A modal dialog without a frame, rather than a Qt::Popup, which closes
  // (cancels) whenever the application loses focus. A click elsewhere in the
  // application does nothing; Esc cancels
  this->setModal(true);
  this->setObjectName("dlgDLSObjectChoice");
  this->setStyleSheet("#dlgDLSObjectChoice { border: 1px solid palette(mid); }");

  // The short version: the question and the buttons, with "?" for the details
  auto *title = new QLabel(tr("Add to the selected object or start a new one?"), this);
  QFont bold = title->font();
  bold.setBold(true);
  title->setFont(bold);
  title->setWordWrap(true);
  auto *text = new QLabel(tr("The AI model is currently working on an object (outlined). Should "
                             "this prompt add to the selected object or start a new object?"),
                          this);
  text->setWordWrap(true);

  // The buttons, with their keys. None of them is the default, so that Enter
  // doesn't answer for the user
  auto *btnAdd = new QPushButton(tr("Add to the selected object (A)"), this);
  auto *btnNew = new QPushButton(tr("New object (N)"), this);
  auto *btnCancel = new QPushButton(tr("Cancel (Esc)"), this);
  auto *btnHelp = new QPushButton(tr("?"), this);
  btnAdd->setObjectName("btnAdd");
  btnNew->setObjectName("btnNew");
  btnCancel->setObjectName("btnCancel");
  btnHelp->setObjectName("btnHelp");
  btnAdd->setShortcut(Qt::Key_A);
  btnNew->setShortcut(Qt::Key_N);
  btnHelp->setToolTip(tr("Explain these choices"));
  btnHelp->setCheckable(true);
  btnHelp->setFixedWidth(btnHelp->sizeHint().height());
  for (auto *b : { btnAdd, btnNew, btnCancel, btnHelp })
  {
    b->setAutoDefault(false);
    b->setDefault(false);
  }

  connect(btnAdd, &QPushButton::clicked, this, [this]() {
    m_Choice = DLSObjectChoiceDelegate::ADD;
    accept();
  });
  connect(btnNew, &QPushButton::clicked, this, [this]() {
    m_Choice = DLSObjectChoiceDelegate::NEW;
    accept();
  });
  connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);

  // The long version adds the explanation of both choices and the tip. It goes
  // under the buttons, so that they don't move when it's shown
  m_Details = new QWidget(this);
  auto *bullets = new QLabel(
    tr("<ul style=\"margin-left: -24px\">"
       "<li><b>Add to the selected object:</b> the AI will modify the selected object, "
       "extending it to the voxels indicated by your prompt.</li>"
       "<li><b>New object:</b> the selected object will not be modified, and AI will use "
       "your prompt to create a new object. This is recommended if you are segmenting "
       "multiple disjoint lesions or structures with the same label. You can resume "
       "working on the selected object by clicking on it later.</li></ul>"),
    m_Details);
  bullets->setWordWrap(true);

  auto *tip = new QLabel(lasso ? tr("Tip: holding Shift when you accept the polygon always adds "
                                    "to the selected object without asking. Esc deselects the "
                                    "selected object.")
                               : tr("Tip: Shift-click always adds to the selected object without "
                                    "asking. Esc deselects the selected object."),
                         m_Details);
  tip->setWordWrap(true);
  tip->setEnabled(false);

  auto *details = new QVBoxLayout(m_Details);
  details->setContentsMargins(0, 0, 0, 0);
  details->addWidget(bullets);
  details->addWidget(tip);

  auto *buttons = new QHBoxLayout();
  buttons->addWidget(btnAdd);
  buttons->addWidget(btnNew);
  buttons->addWidget(btnCancel);
  buttons->addStretch(1);
  buttons->addWidget(btnHelp);

  auto *layout = new QVBoxLayout(this);
  layout->addWidget(title);
  layout->addWidget(text);
  layout->addLayout(buttons);
  layout->addWidget(m_Details);

  // The details stay open (or closed) for the rest of the session, since a
  // user who wanted them once probably still finds them useful
  connect(btnHelp, &QPushButton::toggled, this, &DLSObjectChoicePopup::ShowDetails);
  btnHelp->setChecked(m_DetailsShown);
  m_Details->setVisible(m_DetailsShown);

  // The width follows the text, so that translations fit: wide enough for
  // the buttons, with a little room to spare, and the title on one line, but
  // not so wide that the text gets hard to read (the title wraps then). The
  // buttons never wrap, so they always fit
  int margins = layout->contentsMargins().left() + layout->contentsMargins().right();
  int w_title = QFontMetrics(bold).horizontalAdvance(title->text());
  int w_buttons = buttons->sizeHint().width() + this->fontMetrics().averageCharWidth() * 6;
  int w_max = this->fontMetrics().averageCharWidth() * 80;
  int w = std::max(std::min(w_title, w_max), w_buttons);
  this->setFixedWidth(w + margins);
  this->FitHeight();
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
  m_Details->setVisible(show);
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

DLSObjectChoiceDelegate::Choice
QtDLSObjectChoiceDelegate::AskAddOrNew(DLSObjectInteractionModel                 *model,
                                       const DLSInteractionModel::Interaction &it)
{
  // The slice view the interaction was made in
  SliceViewPanel    *panel = m_Window->GetSlicePanel(it.axis);
  QWidget           *canvas = panel->findChild<QWidget *>("sliceViewCanvas");
  GenericSliceModel *sm = m_Window->GetModel()->GetSliceModel(it.axis);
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
  if (const DLSMask *sel = model->GetSelectedMask())
    avoid.push_back(box(*sel));
  if (!it.drawing.IsEmpty())
    avoid.push_back(box(it.drawing));

  DLSObjectChoicePopup popup(m_Window, it.prompt.type == AbstractDLSBackend::Prompt::LASSO);
  popup.PlaceNear(where, avoid, m_Window->frameGeometry());
  popup.exec();
  return popup.result() == QDialog::Accepted ? popup.GetChoice() : CANCEL;
}
