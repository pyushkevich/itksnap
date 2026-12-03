#ifndef DLSSIMPLEINTERACTIONMODEL_H
#define DLSSIMPLEINTERACTIONMODEL_H

#include "DLSInteractionModel.h"

/**
  The AI brush and lasso with deep learning models that don't work with
  objects: 2D models (like SAM2), and 3D models on servers that can't restore
  their state. The server keeps its own state between interactions (it starts
  over when the active label changes), and each result replaces the voxels of
  the active label, by the paint over rule, with an undo point.
  */
class DLSSimpleInteractionModel : public DLSInteractionModel
{
public:
  irisITKObjectMacro(DLSSimpleInteractionModel, DLSInteractionModel)

protected:
  DLSSimpleInteractionModel() {}
  virtual ~DLSSimpleInteractionModel() {}

  Outcome DoInteract(const Interaction &it) override;
};

#endif // DLSSIMPLEINTERACTIONMODEL_H
