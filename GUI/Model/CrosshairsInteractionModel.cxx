#include "CrosshairsInteractionModel.h"
#include "DisplayMappingPolicy.h"
#include "GenericSliceModel.h"
#include "ImageWrapperBase.h"
#include "IRISApplication.h"
#include "OrthogonalSliceCursorNavigationModel.h"
#include <algorithm>
#include <cmath>

void CrosshairsInteractionModel::SetNavigationModel(OrthogonalSliceCursorNavigationModel *model)
{
  m_Model = model;
  this->SetParentModel(model->GetParent());
}

void CrosshairsInteractionModel::SetButtonsForCrosshairsMode()
{
  m_CursorButton = SlicePointerEvent::LEFT;
  m_ZoomButton = SlicePointerEvent::RIGHT;
  m_PanButton = SlicePointerEvent::MIDDLE;
}

void CrosshairsInteractionModel::SetButtonsForZoomPanMode()
{
  m_CursorButton = SlicePointerEvent::MIDDLE;
  m_ZoomButton = SlicePointerEvent::RIGHT;
  m_PanButton = SlicePointerEvent::LEFT;
}

SlicePointerEvent::Button CrosshairsInteractionModel::GetEmulatedButton(const SlicePointerEvent &ev) const
{
  if (ev.button == SlicePointerEvent::LEFT && ev.modifiers == SlicePointerEvent::CTRL)
    return SlicePointerEvent::RIGHT;
  if (ev.button == SlicePointerEvent::LEFT && ev.modifiers == SlicePointerEvent::ALT)
    return m_AltClickMovesCursor ? m_CursorButton : SlicePointerEvent::MIDDLE;
  return ev.button;
}

void CrosshairsInteractionModel::BeginDrag(SlicePointerEvent::Button button, const Vector3d &xSpace)
{
  if (button == m_CursorButton)
    m_Model->UpdateCursor(Vector2d(xSpace[0], xSpace[1]), IRISApplication::CURSOR_DRAG_START);
  else if (button == m_ZoomButton)
    m_Model->BeginZoom();
  else if (button == m_PanButton)
    m_Model->BeginPan();
}

bool CrosshairsInteractionModel::OnPress(const SlicePointerEvent &ev)
{
  m_DragButton = this->GetEmulatedButton(ev);

  // Shift+Ctrl+click picks the paint over label. Ctrl+click may pick the
  // active label or zoom, and we only know which when the mouse moves or the
  // button is released (#208)
  LabelPickKind pick = this->GetLabelPickKind(ev);
  if (pick == PICK_PAINT_OVER)
  {
    this->PickLabelAt(pick, m_XSlice);
    m_LabelPickInProgress = true;
    return true;
  }
  else if (pick == PICK_ACTIVE_LABEL)
  {
    m_ZoomOrPickPending = true;
    return true;
  }

  // The press has to be over an image, and not over a thumbnail
  if (!this->IsOverFullLayer())
    return false;

  this->BeginDrag(m_DragButton, m_XSpace);
  return true;
}

bool CrosshairsInteractionModel::OnMove(const SlicePointerEvent &ev)
{
  if (m_LabelPickInProgress)
    return true;

  // Once the mouse has moved a few pixels after a Ctrl+click, it is a drag
  if (m_ZoomOrPickPending)
  {
    if (this->GetNumberOfPixelsMoved(ev) < 4)
      return true;
    m_ZoomOrPickPending = false;
    this->BeginDrag(m_DragButton, m_LastPressXSpace);
  }

  if (!this->IsDragging())
    return false;

  Vector3d dx = m_XSpace - m_LastPressXSpace;
  if (m_DragButton == m_CursorButton)
    m_Model->UpdateCursor(Vector2d(m_XSpace[0], m_XSpace[1]), IRISApplication::CURSOR_DRAG);
  else if (m_DragButton == m_ZoomButton)
    m_Model->ProcessZoomGesture(std::pow(1.02, dx[1]));
  else if (m_DragButton == m_PanButton)
    m_Model->ProcessPanGesture(Vector2d(dx[0], dx[1]));
  return true;
}

bool CrosshairsInteractionModel::OnRelease(const SlicePointerEvent &)
{
  if (m_LabelPickInProgress)
  {
    m_LabelPickInProgress = false;
    return true;
  }

  // A Ctrl+click without moving the mouse picks the active label
  if (m_ZoomOrPickPending)
  {
    m_ZoomOrPickPending = false;
    this->PickLabelAt(PICK_ACTIVE_LABEL, m_LastPressXSlice);
    return true;
  }

  if (!this->IsDragging())
    return false;

  if (m_DragButton == m_CursorButton)
    m_Model->UpdateCursor(Vector2d(m_XSpace[0], m_XSpace[1]), IRISApplication::CURSOR_DRAG_END);
  else if (m_DragButton == m_ZoomButton)
    m_Model->EndZoom();
  else if (m_DragButton == m_PanButton)
    m_Model->EndPan();
  return true;
}

bool CrosshairsInteractionModel::OnPinch(const SlicePointerEvent &ev)
{
  if (ev.type == SlicePointerEvent::PINCH_BEGIN)
  {
    m_Model->BeginZoom();
    return true;
  }

  m_Model->ProcessZoomGesture(ev.pinch_scale);
  if (ev.type == SlicePointerEvent::PINCH_END)
    m_Model->EndZoom();
  return true;
}

bool CrosshairsInteractionModel::OnKey(const SliceKeyEvent &ev)
{
  if (!m_ParentModel->IsSliceInitialized())
    return false;

  Vector3i dx(0, 0, 0);
  switch (ev.key)
  {
    case SliceKeyEvent::KEY_UP: dx[1] = 1; break;
    case SliceKeyEvent::KEY_DOWN: dx[1] = -1; break;
    case SliceKeyEvent::KEY_LEFT: dx[0] = -1; break;
    case SliceKeyEvent::KEY_RIGHT: dx[0] = 1; break;
    case SliceKeyEvent::KEY_PAGE_UP: dx[2] = 1; break;
    case SliceKeyEvent::KEY_PAGE_DOWN: dx[2] = -1; break;
    default: return false;
  }

  // With Ctrl (Cmd on the Mac), the arrow keys pan the view by a tenth of its
  // size instead of moving the cursor, or by half of it with Shift
  bool shift = ev.modifiers & SlicePointerEvent::SHIFT;
  if ((ev.modifiers & SlicePointerEvent::CTRL) && dx[2] == 0)
  {
    double step = shift ? 0.5 : 0.1;
    m_Model->ProcessKeyPan(Vector2d(dx[0] * step, dx[1] * step));
    return true;
  }

  if (shift)
    dx *= 5;
  m_Model->ProcessKeyNavigation(dx);
  return true;
}

bool CrosshairsInteractionModel::OnWheel(const SlicePointerEvent &ev)
{
  // With Shift, the wheel goes through components or time points. Without it,
  // the wheel goes through the slices, which is up to the view (its slider)
  if (ev.modifiers != SlicePointerEvent::SHIFT || !m_ParentModel->IsSliceInitialized())
    return false;

  // On the Mac, Shift turns the wheel sideways
  int step = 0;
  m_WheelTurn += ev.wheel[0] + ev.wheel[1];
  if (std::abs(m_WheelTurn) >= 120.0)
  {
    step = (int)(m_WheelTurn / 120.0);
    m_WheelTurn = 0.0;
  }

  IRISApplication *app = m_ParentModel->GetDriver();
  int              n_tp = (int)app->GetNumberOfTimePoints();

  if (m_HoverLayer && m_HoverLayer->GetNumberOfComponents() > 1)
  {
    // This is only for images that are shown one component at a time
    auto *policy = static_cast<AbstractMultiChannelDisplayMappingPolicy *>(m_HoverLayer->GetDisplayMapping());
    MultiChannelDisplayMode mode = policy->GetDisplayMode();
    if (step != 0 && mode.IsSingleComponent())
    {
      int last = (int)m_HoverLayer->GetNumberOfComponents() - 1;
      mode.SelectedComponent = std::max(0, std::min(last, (int)mode.SelectedComponent + step));
      policy->SetDisplayMode(mode);
    }
    return true;
  }
  else if (n_tp > 1)
  {
    if (step != 0)
      app->SetCursorTimePoint(std::max(0, std::min(n_tp - 1, (int)app->GetCursorTimePoint() + step)));
    return true;
  }
  return false;
}
