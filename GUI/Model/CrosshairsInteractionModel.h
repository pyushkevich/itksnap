#ifndef CROSSHAIRSINTERACTIONMODEL_H
#define CROSSHAIRSINTERACTIONMODEL_H

#include "SliceInteractionModel.h"

class OrthogonalSliceCursorNavigationModel;

/**
  The mouse and the keys in the crosshairs and zoom/pan modes: moving the
  cursor, zooming and panning by dragging, zooming with two fingers, moving the
  cursor or the view with the arrow keys, and going through components or time
  points with Shift and the wheel. Ctrl+click picks labels.

  The crosshairs mode also gets the events that the other modes don't use.
  */
class CrosshairsInteractionModel : public SliceInteractionModel
{
public:
  irisITKObjectMacro(CrosshairsInteractionModel, SliceInteractionModel)

  /** Set the model that does the work. This also sets the parent model */
  void SetNavigationModel(OrthogonalSliceCursorNavigationModel *model);

  /** What the buttons do. In crosshairs mode (the default) the left, right and
      middle buttons move the cursor, zoom and pan. In zoom/pan mode the left
      and middle buttons are swapped */
  void SetButtonsForCrosshairsMode();
  void SetButtonsForZoomPanMode();

  /** Option+click (Alt+click elsewhere) normally stands in for the middle
      button, which pans in crosshairs mode. When this mode is only the
      fallback behind a mode that draws or edits, Option+click moves the cursor
      instead, as the tooltips of those modes say */
  irisSetMacro(AltClickMovesCursor, bool)
  irisGetMacro(AltClickMovesCursor, bool)

protected:
  CrosshairsInteractionModel() { this->SetButtonsForCrosshairsMode(); }
  virtual ~CrosshairsInteractionModel() {}

  bool OnLabelPick(LabelPickKind kind) override;
  bool OnPress(const SlicePointerEvent &ev) override;
  bool OnMove(const SlicePointerEvent &ev) override;
  bool OnRelease(const SlicePointerEvent &ev) override;
  bool OnWheel(const SlicePointerEvent &ev) override;
  bool OnPinch(const SlicePointerEvent &ev) override;
  bool OnKey(const SliceKeyEvent &ev) override;

  // The button that a press stands for. The left button with Ctrl or Alt
  // stands in for the right and middle buttons
  SlicePointerEvent::Button GetEmulatedButton(const SlicePointerEvent &ev) const;

  // Start what the (emulated) button does when dragged. The position is where
  // it was pressed
  void BeginDrag(SlicePointerEvent::Button button, const Vector3d &xSpace);

  OrthogonalSliceCursorNavigationModel *m_Model = nullptr;

  // What the buttons do
  SlicePointerEvent::Button m_CursorButton, m_ZoomButton, m_PanButton;

  // The emulated button of the last press. We go by this until the release, so
  // that letting go of a modifier key first doesn't end a different action
  SlicePointerEvent::Button m_DragButton = SlicePointerEvent::NO_BUTTON;

  bool m_AltClickMovesCursor = false;

  // Ctrl+click is used both to zoom (as the right button) and to pick the
  // active label (#208). This is set from the press until we know which: a
  // drag zooms, and a click without moving picks the label
  bool m_ZoomOrPickPending = false;

  // How far the wheel has turned with Shift since the last step. A trackpad
  // gives many small turns
  double m_WheelTurn = 0.0;
};

#endif // CROSSHAIRSINTERACTIONMODEL_H
