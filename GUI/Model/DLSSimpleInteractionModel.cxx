#include "DLSSimpleInteractionModel.h"

DLSSimpleInteractionModel::Outcome DLSSimpleInteractionModel::DoInteract(const Interaction &it)
{
  // The backend applies the result and stores the undo point
  return m_Backend->PerformSimpleInteraction(it.model_id, it.layer, it.prompt, it.axis) ? APPLIED : NOTHING;
}
