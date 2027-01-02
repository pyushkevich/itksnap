#include "SliceInteractionModel.h"
#include "GenericSliceModel.h"
#include "GlobalUIModel.h"
#include "DisplayLayoutModel.h"
#include "DLSObjectInteractionModel.h"
#include "GenericImageData.h"
#include "IRISApplication.h"
#include "LabelPickingModel.h"
#include "UIReporterDelegates.h"
#include <cmath>

SliceInteractionModel::SliceInteractionModel()
{
  m_XSpace.fill(0.0);
  m_XSlice.fill(0.0);
  m_LastPressXSpace.fill(0.0);
  m_LastPressXSlice.fill(0.0);
  m_LastPressPosition.fill(0.0);
  m_Cell.fill(0);
  m_DLSHoverVoxel.fill(0);
}

bool SliceInteractionModel::ProcessEvent(const SlicePointerEvent &ev)
{
  this->HandleMissedReleases(ev);
  if (m_PassCursorClicks && this->IsPassedCursorClick(ev))
    return false;

  this->LocateEvent(ev);
  bool accepted = this->HandleLabelPick(ev) || this->Dispatch(ev);
  this->UpdateButtonStatus(ev, accepted);

  // The layer may be gone by the next event
  m_HoverLayer = nullptr;
  return accepted;
}

void SliceInteractionModel::HandleMissedReleases(const SlicePointerEvent &ev)
{
  bool press = ev.type == SlicePointerEvent::PRESS || ev.type == SlicePointerEvent::DOUBLE_PRESS;
  if (!press && ev.type != SlicePointerEvent::MOVE)
    return;

  // If a button is pressed that we think is down, we missed its release too
  int down = ev.buttons_down;
  if (down >= 0 && press)
    down &= ~ev.button;

  if (down >= 0)
  {
    if (!(down & SlicePointerEvent::LEFT))
      m_CursorClickInProgress = false;

    // The drag ends where the pointer was last seen, not where it is now
    for (auto button : { SlicePointerEvent::LEFT, SlicePointerEvent::RIGHT, SlicePointerEvent::MIDDLE })
    {
      if (StatusOf(button) == NOT_PRESSED || (down & button))
        continue;
      SlicePointerEvent up(SlicePointerEvent::RELEASE, m_LastPosition, button, ev.modifiers);
      if (!this->HandleLabelPick(up))
        this->Dispatch(up);
      this->UpdateButtonStatus(up, true);
    }
  }
  m_LastPosition = ev.position;
}

bool SliceInteractionModel::IsPassedCursorClick(const SlicePointerEvent &ev)
{
  // A press decides whether this is a cursor click, and the moves and the
  // release that follow it go the same way, even if Option is let go of in the
  // meantime
  bool pass = m_CursorClickInProgress;
  switch (ev.type)
  {
    case SlicePointerEvent::PRESS:
    case SlicePointerEvent::DOUBLE_PRESS:
      m_CursorClickInProgress =
        ev.button == SlicePointerEvent::LEFT && ev.modifiers == SlicePointerEvent::ALT;
      return m_CursorClickInProgress;
    case SlicePointerEvent::MOVE:
      return pass;
    case SlicePointerEvent::RELEASE:
      if (ev.button == SlicePointerEvent::LEFT)
        m_CursorClickInProgress = false;
      return pass;
    default:
      return false;
  }
}

void SliceInteractionModel::LocateEvent(const SlicePointerEvent &ev)
{
  m_HoverLayer = nullptr;
  if (!m_ParentModel || !m_ParentModel->IsSliceInitialized())
    return;

  // Entering, leaving and pinching don't happen at a place that matters
  bool wheel = ev.type == SlicePointerEvent::WHEEL;
  if (!wheel && ev.type != SlicePointerEvent::PRESS && ev.type != SlicePointerEvent::RELEASE &&
      ev.type != SlicePointerEvent::MOVE && ev.type != SlicePointerEvent::DOUBLE_PRESS)
    return;

  // The layer under the pointer. The layout has y pointing up
  ViewportSizeReporter *reporter = m_ParentModel->GetSizeReporter();
  m_HoverLayer = m_ParentModel->GetContextLayerAtPosition(
    (int)std::lround(ev.position[0]),
    (int)reporter->GetLogicalViewportSize()[1] - (int)std::lround(ev.position[1]),
    m_HoverLayerIsThumbnail);

  // The wheel does not change where a drag is
  if (wheel)
    return;

  // The position in actual pixels, still with y pointing down
  double ratio = reporter->GetViewportPixelRatio();
  int    xpix = (int)((int)ev.position[0] * ratio);
  int    ypix = (int)((int)ev.position[1] * ratio);
  int    hpix = (int)reporter->GetViewportSize()[1];

  // The size and the number of the layout cells
  Vector2ui size = m_ParentModel->GetSize();
  Vector2ui cells =
    m_ParentModel->GetParentUI()->GetDisplayLayoutModel()->GetSliceViewLayerTilingModel()->GetValue();
  int width = (int)size[0], height = (int)size[1];
  int nrows = (int)cells[0], ncols = (int)cells[1];
  if (width <= 0 || height <= 0)
    return;

  // Which cell is the pointer in? When dragging, we stay in the cell where the
  // drag began. Outside of all cells, we use the first one
  if (!this->IsDragging())
  {
    int row = ypix / height, col = xpix / width;
    if (xpix < 0 || ypix < 0 || row >= nrows || col >= ncols)
      row = col = 0;
    m_Cell = Vector2ui(row, col);
  }

  // The position in the cell, now with y pointing up
  m_XSpace[0] = xpix - (int)m_Cell[1] * width;
  m_XSpace[1] = (hpix - 1 - ypix) - (nrows - 1 - (int)m_Cell[0]) * height;
  m_XSpace[2] = 0.0;
  m_XSlice = m_ParentModel->MapWindowToSlice(Vector2d(m_XSpace[0], m_XSpace[1]));
}

bool SliceInteractionModel::Dispatch(const SlicePointerEvent &ev)
{
  switch (ev.type)
  {
    case SlicePointerEvent::PRESS: return this->OnPress(ev);
    case SlicePointerEvent::RELEASE: return this->OnRelease(ev);
    case SlicePointerEvent::DOUBLE_PRESS: return this->OnDoubleClick(ev);
    case SlicePointerEvent::MOVE: return this->OnMove(ev);
    case SlicePointerEvent::ENTER: return this->OnEnter(ev);
    case SlicePointerEvent::LEAVE: return this->OnLeave(ev);
    case SlicePointerEvent::WHEEL: return this->OnWheel(ev);
    case SlicePointerEvent::PINCH_BEGIN:
    case SlicePointerEvent::PINCH_UPDATE:
    case SlicePointerEvent::PINCH_END: return this->OnPinch(ev);
  }
  return false;
}

SliceInteractionModel::ButtonStatus &SliceInteractionModel::StatusOf(SlicePointerEvent::Button button)
{
  return button == SlicePointerEvent::RIGHT    ? m_RightStatus
         : button == SlicePointerEvent::MIDDLE ? m_MiddleStatus
                                               : m_LeftStatus;
}

void SliceInteractionModel::UpdateButtonStatus(const SlicePointerEvent &ev, bool accepted)
{
  if (ev.button == SlicePointerEvent::NO_BUTTON)
    return;

  if (ev.type == SlicePointerEvent::PRESS)
  {
    StatusOf(ev.button) = accepted ? PRESS_ACCEPTED : PRESS_IGNORED;
    if (accepted)
    {
      m_LastPressPosition = ev.position;
      m_LastPressXSpace = m_XSpace;
      m_LastPressXSlice = m_XSlice;
    }
  }
  else if (ev.type == SlicePointerEvent::RELEASE)
    StatusOf(ev.button) = NOT_PRESSED;
}

bool SliceInteractionModel::IsDragging() const
{
  return m_LeftStatus == PRESS_ACCEPTED || m_RightStatus == PRESS_ACCEPTED ||
         m_MiddleStatus == PRESS_ACCEPTED;
}

bool SliceInteractionModel::IsHovering() const
{
  return m_LeftStatus == NOT_PRESSED && m_RightStatus == NOT_PRESSED && m_MiddleStatus == NOT_PRESSED;
}

double SliceInteractionModel::GetNumberOfPixelsMoved(const SlicePointerEvent &ev) const
{
  return (ev.position - m_LastPressPosition).magnitude();
}

void SliceInteractionModel::SetMouseCursor(SliceMouseCursor cursor)
{
  if (cursor == m_MouseCursor)
    return;
  m_MouseCursor = cursor;
  this->InvokeEvent(MouseCursorChangeEvent());
}

void SliceInteractionModel::Warn(const IRISWarning &warning)
{
  m_LastWarning = warning;
  this->InvokeEvent(InteractionWarningEvent());
}

SliceInteractionModel::LabelPickKind
SliceInteractionModel::GetLabelPickKind(const SlicePointerEvent &ev) const
{
  if (ev.button != SlicePointerEvent::LEFT || !this->IsOverFullLayer())
    return NO_LABEL_PICK;
  return GetLabelPickKind(ev.modifiers);
}

SliceInteractionModel::LabelPickKind SliceInteractionModel::GetLabelPickKind(int modifiers)
{
  // Only Ctrl and Shift may be held, so that other combinations keep working
  if (modifiers == SlicePointerEvent::CTRL)
    return PICK_ACTIVE_LABEL;
  if (modifiers == (SlicePointerEvent::CTRL | SlicePointerEvent::SHIFT))
    return PICK_PAINT_OVER;
  return NO_LABEL_PICK;
}

bool SliceInteractionModel::HandleLabelPick(const SlicePointerEvent &ev)
{
  switch (ev.type)
  {
    case SlicePointerEvent::PRESS:
    case SlicePointerEvent::DOUBLE_PRESS:
    {
      LabelPickKind kind = this->GetLabelPickKind(ev);
      if (kind == NO_LABEL_PICK || !this->OnLabelPick(kind))
        return false;
      m_LabelPickInProgress = true;
      return true;
    }
    case SlicePointerEvent::MOVE:
      return m_LabelPickInProgress;
    case SlicePointerEvent::RELEASE:
    {
      bool used = m_LabelPickInProgress;
      m_LabelPickInProgress = false;
      return used;
    }
    default:
      return false;
  }
}

void SliceInteractionModel::PickLabelAt(LabelPickKind kind, const Vector3d &xSlice)
{
  // The voxel is found the same way as when clicking moves the cursor there
  Vector3i voxel = to_int(m_ParentModel->MapSliceToImage(xSlice));
  auto     region = m_ParentModel->GetDriver()->GetCurrentImageData()->GetFullExtentImageRegion();
  if (!region.IsInside(to_itkIndex(voxel)))
    return;

  LabelPickingModel *picker = m_ParentModel->GetParentUI()->GetLabelPickingModel();
  if (kind == PICK_ACTIVE_LABEL)
    picker->PickActiveLabel(voxel);
  else if (kind == PICK_PAINT_OVER)
    picker->PickPaintOver(voxel);
}

void SliceInteractionModel::PickObjectOrLabelAt(LabelPickKind kind, const Vector3d &xSlice, bool objects)
{
  DLSInteractionModel *dls = m_ParentModel->GetParentUI()->GetActiveDLSInteractionModel();
  if (!objects || kind != PICK_ACTIVE_LABEL || !dls || !dls->UsesObjects())
  {
    this->PickLabelAt(kind, xSlice);
    return;
  }

  // Outside of the segmentation there is nothing to pick, and Pick() says so
  try
  {
    dls->Pick(to_int(m_ParentModel->MapSliceToImage(xSlice)));
  }
  catch (std::exception &exc)
  {
    this->Warn(IRISWarning("%s", exc.what()));
  }
}

bool SliceInteractionModel::DeselectDLSObject()
{
  DLSInteractionModel *dls = m_ParentModel->GetParentUI()->GetActiveDLSInteractionModel();
  if (!dls || !dls->UsesObjects())
    return false;

  dls->Deselect();
  return true;
}

void SliceInteractionModel::UpdateDLSHover(bool active, const Vector3i &voxel, int modifiers)
{
  m_DLSHoverActive = active;
  m_DLSHoverVoxel = voxel;

  // Only the object model highlights anything, and only while its tool is in
  // use with a deep learning model that works with objects
  GlobalUIModel             *ui = m_ParentModel->GetParentUI();
  DLSObjectInteractionModel *objects = ui->GetDLSObjectInteractionModel();
  unsigned int               view = m_ParentModel->GetId();
  if (active && ui->GetActiveDLSInteractionModel() == objects)
    objects->SetHover(view, voxel, GetLabelPickKind(modifiers) == PICK_ACTIVE_LABEL);
  else
    objects->ClearHover(view);

  // A pointing hand over a region that a click would select
  bool over = objects->GetHoverMask(view) != nullptr;
  if (over != m_DLSHoverCursorShown)
  {
    m_DLSHoverCursorShown = over;
    this->SetMouseCursor(over ? MOUSE_CURSOR_POINTING_HAND : MOUSE_CURSOR_DEFAULT);
  }
}

void SliceInteractionModel::UpdateDLSHoverModifiers(int modifiers)
{
  this->UpdateDLSHover(m_DLSHoverActive, m_DLSHoverVoxel, modifiers);
}
