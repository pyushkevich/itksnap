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

  /** What the user chose. It is cancel until one of the buttons is pressed,
      so closing the popup with Esc cancels */
  DLSObjectChoiceDelegate::Choice GetChoice() const { return m_Choice; }

  /**
    Put the popup next to a point, on the side where it covers the least of
    some rectangles (the selected object, the drawing) and not the point, and
    within the bounds (the main window) if it fits. All in global coordinates
  */
  void PlaceNear(const QPoint &where, const std::vector<QRect> &avoid, const QRect &bounds);

  /** Put the popup next to an interaction in its slice view, on the side where
      it covers the least of the selected object and of what was drawn */
  void PlaceNearInteraction(MainImageWindow *window, const DLSInteractionModel::Interaction &it);

private slots:
  // Show or hide the explanation of the two choices (the "?" button)
  void ShowDetails(bool show);

private:
  // Make the popup exactly as tall as its contents at its width
  void FitHeight();

  // The user's choice (see GetChoice)
  DLSObjectChoiceDelegate::Choice m_Choice = DLSObjectChoiceDelegate::CANCEL;

  // The widgets of the popup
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
  // The main window has the slice views, and the popup is kept inside it
  QtDLSObjectChoiceDelegate(MainImageWindow *window)
    : m_Window(window)
  {}

  /** Show the popup and wait for the user to choose */
  Choice AskAddOrNew(DLSObjectInteractionModel                 *model,
                     const DLSInteractionModel::Interaction &it) override;

private:
  // The main window (see the constructor)
  MainImageWindow *m_Window;
};

#endif // DLSOBJECTCHOICEPOPUP_H
