#include "SliceInteractionCoordinator.h"
#include "CrosshairsInteractionModel.h"
#include "GlobalUIModel.h"
#include "itkCommand.h"

SliceInteractionCoordinator::~SliceInteractionCoordinator()
{
  // The modes may live longer than we do, so we stop listening to them
  this->Assign(m_Thumbnail, nullptr);
  for (auto &it : m_Modes)
    this->Assign(it.second, nullptr);
}

void SliceInteractionCoordinator::SetParentModel(GlobalUIModel *parent)
{
  m_ParentModel = parent;

  // Each mode has a mouse cursor of its own
  Rebroadcast(parent, ToolbarModeChangeEvent(), MouseCursorChangeEvent());
}

void SliceInteractionCoordinator::Assign(Slot &slot, SliceInteractionModel *mode)
{
  if (slot.mode)
  {
    slot.mode->RemoveObserver(slot.cursor_tag);
    slot.mode->RemoveObserver(slot.warning_tag);
  }

  slot.mode = mode;
  if (mode)
  {
    auto command = itk::MemberCommand<Self>::New();
    command->SetCallbackFunction(this, &Self::OnModeEvent);
    slot.cursor_tag = mode->AddObserver(MouseCursorChangeEvent(), command);
    slot.warning_tag = mode->AddObserver(InteractionWarningEvent(), command);
  }
}

void SliceInteractionCoordinator::SetThumbnailMode(SliceInteractionModel *mode)
{
  this->Assign(m_Thumbnail, mode);
}

void SliceInteractionCoordinator::SetMode(ToolbarModeType tool, SliceInteractionModel *mode)
{
  this->Assign(m_Modes[tool], mode);
}

SliceInteractionModel *SliceInteractionCoordinator::GetMode(ToolbarModeType tool) const
{
  auto it = m_Modes.find(tool);
  return it == m_Modes.end() ? nullptr : it->second.mode.GetPointer();
}

SliceInteractionModel *SliceInteractionCoordinator::GetActiveMode() const
{
  return this->GetMode(m_ParentModel->GetGlobalState()->GetToolbarMode());
}

template <class TFunction> bool SliceInteractionCoordinator::PassAlong(TFunction f)
{
  // We hold on to the modes, and look up the active one now, since handling
  // the event may change the tool
  SmartPtr<SliceInteractionModel> thumbnail = m_Thumbnail.mode;
  SmartPtr<SliceInteractionModel> active = this->GetActiveMode();
  SmartPtr<SliceInteractionModel> crosshairs = this->GetMode(CROSSHAIRS_MODE);

  if (thumbnail && f(thumbnail.GetPointer()))
    return true;
  if (active && active != crosshairs && f(active.GetPointer()))
    return true;
  return crosshairs && f(crosshairs.GetPointer());
}

bool SliceInteractionCoordinator::ProcessEvent(const SlicePointerEvent &ev)
{
  // Modes that draw or edit let Option+click through, and then the crosshairs
  // mode moves the cursor with it (in crosshairs mode itself, it pans)
  SliceInteractionModel *active = this->GetActiveMode(), *crosshairs = this->GetMode(CROSSHAIRS_MODE);
  if (auto *cim = dynamic_cast<CrosshairsInteractionModel *>(crosshairs))
    cim->SetAltClickMovesCursor(active && active != crosshairs && active->GetPassCursorClicks());

  return this->PassAlong([&ev](SliceInteractionModel *mode) { return mode->ProcessEvent(ev); });
}

bool SliceInteractionCoordinator::ProcessKeyEvent(const SliceKeyEvent &ev)
{
  return this->PassAlong([&ev](SliceInteractionModel *mode) { return mode->ProcessKeyEvent(ev); });
}

void SliceInteractionCoordinator::ProcessModifiers(int modifiers)
{
  this->PassAlong([modifiers](SliceInteractionModel *mode) {
    mode->ProcessModifiers(modifiers);
    return false;
  });
}

SliceMouseCursor SliceInteractionCoordinator::GetMouseCursor() const
{
  SliceInteractionModel *active = this->GetActiveMode();
  return active ? active->GetMouseCursor() : MOUSE_CURSOR_DEFAULT;
}

void SliceInteractionCoordinator::OnModeEvent(itk::Object *source, const itk::EventObject &event)
{
  if (InteractionWarningEvent().CheckEvent(&event))
  {
    m_LastWarning = static_cast<SliceInteractionModel *>(source)->GetLastWarning();
    this->InvokeEvent(InteractionWarningEvent());
  }
  else if (source == this->GetActiveMode())
    this->InvokeEvent(MouseCursorChangeEvent());
}
