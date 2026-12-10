#ifndef DLSOBJECTCHOICEPOPUP_H
#define DLSOBJECTCHOICEPOPUP_H

#include <QDialog>
#include <vector>
#include "DLSObjectInteractionModel.h"

class MainImageWindow;

namespace Ui {
class DLSObjectChoicePopup;
}

/**
  The popup that asks whether an AI brush or lasso interaction that touches
  no object adds to the selected object or starts a new one (#217). It has
  buttons for both (keys A and N) and for cancel (Esc). It's short by default,
  and the "?" button expands it with an explanation of both choices, since the
  question can come as a surprise the first time
*/
class DLSObjectChoicePopup : public QDialog
{
  Q_OBJECT

public:
  // The tip in the details is about Shift+click for the brush, and about Shift
  // when accepting the polygon for the lasso
  DLSObjectChoicePopup(QWidget *parent, bool lasso);
  ~DLSObjectChoicePopup();

  DLSObjectChoiceDelegate::Choice GetChoice() const { return m_Choice; }

  /**
    Put the popup next to a point, on the side where it covers the least of
    some rectangles (the selected object, the drawing) and not the point, and
    within the bounds (the main window) if it fits. All in global coordinates
  */
  void PlaceNear(const QPoint &where, const std::vector<QRect> &avoid, const QRect &bounds);

private slots:
  void ShowDetails(bool show);

private:
  // Make the popup exactly as tall as its contents at its width
  void FitHeight();

  DLSObjectChoiceDelegate::Choice m_Choice = DLSObjectChoiceDelegate::CANCEL;

  Ui::DLSObjectChoicePopup *ui;

  // Whether the explanation was last shown (by the "?" button)
  static bool m_DetailsShown;

  // Where the popup was placed, to place it again when it changes size
  bool               m_Placed = false;
  QPoint             m_Where;
  std::vector<QRect> m_Avoid;
  QRect              m_Bounds;
};

/**
  Asks with the popup above, next to where the interaction was made in its
  slice view
*/
class QtDLSObjectChoiceDelegate : public DLSObjectChoiceDelegate
{
public:
  QtDLSObjectChoiceDelegate(MainImageWindow *window)
    : m_Window(window)
  {}

  Choice AskAddOrNew(DLSObjectInteractionModel                 *model,
                     const DLSInteractionModel::Interaction &it) override;

private:
  MainImageWindow *m_Window;
};

#endif // DLSOBJECTCHOICEPOPUP_H
