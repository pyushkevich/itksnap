#ifndef SLICEINTERACTIONMODEL_H
#define SLICEINTERACTIONMODEL_H

#include "AbstractModel.h"
#include "IRISException.h"
#include "SlicePointerEvent.h"

class GenericSliceModel;
class ImageWrapperBase;

/** The mouse cursors that the interaction models can ask a view to show */
enum SliceMouseCursor
{
  MOUSE_CURSOR_DEFAULT,
  MOUSE_CURSOR_ARROW,
  MOUSE_CURSOR_POINTING_HAND,
  MOUSE_CURSOR_OPEN_HAND,
  MOUSE_CURSOR_CLOSED_HAND
};

/**
  Parent class of the models that decide what the mouse does in a slice view,
  one for each interaction mode (crosshairs, paintbrush, polygon, etc.).

  ProcessEvent() works out what the pointer is over, calls the On...() method
  for the event, and returns whether the event was used. Events that were not
  used go to the next mode (e.g., from the paintbrush to the crosshairs). A
  mode that uses the press of a button is dragging until that button is
  released.

  The view shows the mouse cursor that the model asks for, and its warnings.
  This class knows nothing of the toolkit, so that Qt and the web version of
  ITK-SNAP can share it.
  */
class SliceInteractionModel : public AbstractModel
{
public:
  irisITKObjectMacro(SliceInteractionModel, AbstractModel)

  /** Fired when the view should show another mouse cursor */
  itkEventMacro(MouseCursorChangeEvent, IRISEvent)

  /** Fired when there is a warning to show to the user, see GetLastWarning() */
  itkEventMacro(InteractionWarningEvent, IRISEvent)

  FIRES(MouseCursorChangeEvent)
  FIRES(InteractionWarningEvent)

  irisSetMacro(ParentModel, GenericSliceModel *)
  irisGetMacro(ParentModel, GenericSliceModel *)

  /** Handle an event. Returns true if it was used, and then no other mode
      should get it */
  bool ProcessEvent(const SlicePointerEvent &ev);

  /** Handle a key. Returns true if it was used */
  bool ProcessKeyEvent(const SliceKeyEvent &ev) { return this->OnKey(ev); }

  /** Tell the model which modifier keys are down. The view does this when any
      key goes up or down, before it passes on the key */
  void ProcessModifiers(int modifiers) { this->OnModifiers(modifiers); }

  /** Whether this mode lets Option+click (Alt+click elsewhere) through to the
      crosshairs mode behind it, so that the click moves the cursor */
  irisGetMacro(PassCursorClicks, bool)

  /** The mouse cursor to show over the view */
  irisGetMacro(MouseCursor, SliceMouseCursor)

  /** The last warning */
  const IRISWarning &GetLastWarning() const { return m_LastWarning; }

protected:
  SliceInteractionModel();
  virtual ~SliceInteractionModel() {}

  // Ctrl+click (Cmd+click on the Mac) picks the active label from the voxel
  // under the mouse, and Shift+Ctrl+click picks the paint over label (#208)
  enum LabelPickKind { NO_LABEL_PICK, PICK_ACTIVE_LABEL, PICK_PAINT_OVER };

  // What the modes override to handle events. They return true if they used
  // the event. A double click counts as another press, except that it does not
  // start a drag
  virtual bool OnPress(const SlicePointerEvent &) { return false; }
  virtual bool OnDoubleClick(const SlicePointerEvent &ev) { return OnPress(ev); }
  virtual bool OnMove(const SlicePointerEvent &) { return false; }
  virtual bool OnRelease(const SlicePointerEvent &) { return false; }
  virtual bool OnEnter(const SlicePointerEvent &) { return false; }
  virtual bool OnLeave(const SlicePointerEvent &) { return false; }
  virtual bool OnWheel(const SlicePointerEvent &) { return false; }
  virtual bool OnPinch(const SlicePointerEvent &) { return false; }
  virtual bool OnKey(const SliceKeyEvent &) { return false; }
  virtual void OnModifiers(int) {}

  // Ctrl+click or Shift+Ctrl+click over an image, which picks a label in most
  // modes (#208). If this returns true, the click was a pick, and the mode does
  // not get the press, nor the moves and the release after it. Otherwise it is
  // a press like any other
  virtual bool OnLabelPick(LabelPickKind) { return false; }

  // Whether a button is down whose press this mode has used
  bool IsDragging() const;

  // Whether no buttons are down
  bool IsHovering() const;

  // How far the pointer is from the last press, in logical pixels
  double GetNumberOfPixelsMoved(const SlicePointerEvent &ev) const;

  // What the pointer is over. Thumbnails are layers too
  bool IsOverThumbnail() const { return m_HoverLayer && m_HoverLayerIsThumbnail; }
  bool IsOverFullLayer() const { return m_HoverLayer && !m_HoverLayerIsThumbnail; }

  // Ask the view to show a mouse cursor
  void SetMouseCursor(SliceMouseCursor cursor);

  // Ask the view to show a warning
  void Warn(const IRISWarning &warning);

  // Run a function that handles an event and returns whether it was used. If
  // it throws an exception, the event was not used, and the view shows the
  // message, unless it was the user who cancelled
  template <class TFunction> bool WarnOnException(TFunction f)
  {
    try
    {
      return f();
    }
    catch (IRISUserCancelException &)
    {
      // E.g., a request to a deep learning server. There is nothing to report
    }
    catch (std::exception &exc)
    {
      this->Warn(IRISWarning("%s", exc.what()));
    }
    return false;
  }

  // Which label, if any, a press should pick
  LabelPickKind GetLabelPickKind(const SlicePointerEvent &ev) const;

  // Which label, if any, a click with these modifiers would pick. This is also
  // used to tell whether the pick modifier is held as the mouse moves
  static LabelPickKind GetLabelPickKind(int modifiers);

  // Pick a label at the voxel at the given slice coordinates (where the mouse
  // is or was pressed). Clicks outside of the image don't pick anything
  void PickLabelAt(LabelPickKind kind, const Vector3d &xSlice);

  // The same for the AI brush and lasso. When they work with objects,
  // Ctrl/Cmd+click picks the object under the mouse, and with it its label
  // (unless objects is false, e.g., while a polygon is being drawn). Other
  // clicks pick a label as above
  void PickObjectOrLabelAt(LabelPickKind kind, const Vector3d &xSlice, bool objects = true);

  // When the AI brush or lasso works with objects, deselect the selected
  // object (for the Esc key). Returns false if they don't
  bool DeselectDLSObject();

  // When the AI brush or lasso works with objects, the region a click would
  // select is highlighted (see DLSObjectInteractionModel::SetHover), and the
  // mouse cursor becomes a pointing hand over it. The brush and the lasso call
  // this as the mouse moves, with the voxel a click would select, and with
  // active set to false when nothing should be highlighted (e.g., the mouse
  // left the view, or the user is drawing). The pick modifier (Ctrl/Cmd), which
  // highlights objects of any label, is read from the modifiers
  void UpdateDLSHover(bool active, const Vector3i &voxel, int modifiers);

  // The same, when only the modifiers changed (a key went up or down)
  void UpdateDLSHoverModifiers(int modifiers);

  // The slice view that we are in
  GenericSliceModel *m_ParentModel = nullptr;

  // The modes that draw or edit with the left button set this, so that the
  // cursor can be moved with Option+click without leaving them
  bool m_PassCursorClicks = false;

  // Where the current event and the last press that we used are, in the pixels
  // of the layout cell (y up, third coordinate zero), and in slice coordinates
  Vector3d m_XSpace, m_XSlice, m_LastPressXSpace, m_LastPressXSlice;

  // Where the last press that we used was, in the coordinates of the event
  Vector2d m_LastPressPosition;

  // The row and column of the layout cell that the pointer was in when it was
  // last not dragging. A drag stays in the cell where it began
  Vector2ui m_Cell;

  // The layer under the pointer, only set while an event is handled
  ImageWrapperBase *m_HoverLayer = nullptr;
  bool m_HoverLayerIsThumbnail = false;

private:
  enum ButtonStatus
  {
    NOT_PRESSED = 0,
    PRESS_ACCEPTED,       // The button is down, and we used its press (dragging)
    PRESS_IGNORED         // The button is down, and we did not use its press
  };

  // Whether an event belongs to an Option+click that goes to the next mode
  bool IsPassedCursorClick(const SlicePointerEvent &ev);

  // Work out what the pointer is over, before the event is handled
  void LocateEvent(const SlicePointerEvent &ev);

  // Keep track of the buttons, after the event is handled
  void UpdateButtonStatus(const SlicePointerEvent &ev, bool accepted);

  // Call the method for the event
  bool Dispatch(const SlicePointerEvent &ev);

  // Handles the clicks that pick a label. Returns true if the event was part
  // of one
  bool HandleLabelPick(const SlicePointerEvent &ev);

  // Handle the release of buttons that went up without us being told
  void HandleMissedReleases(const SlicePointerEvent &ev);

  // Where the pointer was in the last event that has a position
  Vector2d m_LastPosition = Vector2d(0.0);

  // The status of a button
  ButtonStatus &StatusOf(SlicePointerEvent::Button button);
  ButtonStatus m_LeftStatus = NOT_PRESSED, m_RightStatus = NOT_PRESSED, m_MiddleStatus = NOT_PRESSED;

  // Set from a click that picked a label until the button is released
  bool m_LabelPickInProgress = false;

  // Set from an Option+click until its button is released
  bool m_CursorClickInProgress = false;

  // The last hover of the AI tools, and whether the pointing hand is shown
  bool m_DLSHoverActive = false;
  Vector3i m_DLSHoverVoxel;
  bool m_DLSHoverCursorShown = false;

  SliceMouseCursor m_MouseCursor = MOUSE_CURSOR_DEFAULT;
  IRISWarning m_LastWarning;
};

#endif // SLICEINTERACTIONMODEL_H
