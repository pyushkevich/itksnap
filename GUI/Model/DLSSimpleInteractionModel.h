#ifndef DLSSIMPLEINTERACTIONMODEL_H
#define DLSSIMPLEINTERACTIONMODEL_H

#include "DLSInteractionModel.h"

/**
  The AI brush and lasso with deep learning models that don't work with
  objects: 2D models (like SAM2), and 3D models on servers that can't restore
  their state.

  The server keeps its own state between interactions, i.e., each prompt adds
  to what the prompts before it made, and we only tell it to start over when
  the active label changes. Each result replaces the voxels of the active
  label, by the paint over rule, with an undo point: the voxels in the result
  are painted with the label, and the other voxels of the label are cleared.
  This happens in the part of the segmentation that the deep learning model
  segmented, which is all of it for a 3D model, and one slice for a 2D model
  (see AbstractDLSBackend::Interact).
  */
class DLSSimpleInteractionModel : public DLSInteractionModel
{
public:
  irisITKObjectMacro(DLSSimpleInteractionModel, DLSInteractionModel)

protected:
  DLSSimpleInteractionModel() {}
  virtual ~DLSSimpleInteractionModel() {}

  /** Send the prompt to the server and paint the result. The server is
      told to start over first, if the active label has changed */
  Outcome DoInteract(const Interaction &it) override;

  /**
    Paint a result from the server with the active label, with an undo point.
    Returns whether the segmentation changed
    */
  bool ApplyResult(const DLSMask &result, const char *undo_name);

  // The server's state as we left it after our last interaction (see
  // AbstractDLSBackend::GetStateGeneration), and the active label then. If the
  // state is still ours and the label has changed, the server starts over
  bool m_HaveServerState = false;
  unsigned long m_ServerGeneration = 0;
  LabelType m_ServerLabel = 0;
};

#endif // DLSSIMPLEINTERACTIONMODEL_H
