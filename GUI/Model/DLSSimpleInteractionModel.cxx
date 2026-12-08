#include "DLSSimpleInteractionModel.h"

DLSSimpleInteractionModel::Outcome DLSSimpleInteractionModel::DoInteract(const Interaction &it)
{
  AbstractDLSBackend::Prompt prompt;
  prompt.type = it.type;
  prompt.point = it.point;
  prompt.mask = it.mask;
  prompt.foreground = it.foreground;

  // The backend applies the result and stores the undo point
  return m_Backend->PerformSimpleInteraction(it.model_id, it.layer, prompt, it.axis) ? APPLIED : NOTHING;
}
