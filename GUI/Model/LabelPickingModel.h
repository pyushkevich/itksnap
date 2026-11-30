#ifndef LABELPICKINGMODEL_H
#define LABELPICKINGMODEL_H

#include "AbstractModel.h"
#include "IRISVectorTypes.h"
#include "SNAPCommon.h"

class GlobalUIModel;

/**
  This model lets the user pick the active label and the paint over label by
  clicking on a voxel in a slice view (#208), rather than looking for them in
  the label lists, which is slow when there are many labels.

  Picking the active label sets it to the label of the voxel (the clear label
  on background). Picking the paint over label sets it to the label of the
  voxel. On background, there are three modes that make sense (paint over the
  clear label, over all labels and over all visible labels), so we go back to
  the one that was used last, and if that one is already set, we go to the
  next one. The mode used last is remembered no matter how it was set, and is
  forgotten when a new main image is loaded.

  A label is never painted over itself (that would do nothing), so when a
  pick would make the active label and the paint over label the same, we
  change the other one: the paint over label goes to the background mode
  used last, and the active label goes to the clear label (or, when the clear
  label is picked to be painted over, to the last active label we had).

  After each pick, a LabelPickedEvent is fired, so that the user interface can
  show a short message saying what was picked.
  */
class LabelPickingModel : public AbstractModel
{
public:
  irisITKObjectMacro(LabelPickingModel, AbstractModel)

  /** What the last pick did */
  enum PickResult
  {
    PICKED_ACTIVE_LABEL,
    PICKED_PAINT_OVER,
    PICKED_UNDEFINED_LABEL
  };

  /** Set the parent model */
  void SetParentModel(GlobalUIModel *parent);

  /**
    The label of the active segmentation at a voxel of the reference space.
    The segmentation is sampled through its transform, so that in free
    rotation mode this is the label drawn at that voxel. Outside of the
    segmentation, this is the clear label.
    */
  LabelType GetLabelAtVoxel(const Vector3i &voxel) const;

  /** Make the label at a voxel the active label. Returns false if there is no
      segmentation to pick from */
  bool PickActiveLabel(const Vector3i &voxel);

  /** Make the label at a voxel the paint over label, or on background, go to
      the paint over mode used last, or the next one. Returns false if there
      is no segmentation to pick from */
  bool PickPaintOver(const Vector3i &voxel);

  /** What the last pick did, and the label or paint over mode it set (or for
      PICKED_UNDEFINED_LABEL, the label that is not in the label table) */
  irisGetMacro(LastPickResult, PickResult)
  irisGetMacro(LastPickedLabel, LabelType)
  irisGetMacro(LastPickedDrawOverFilter, DrawOverFilter)

  /** Whether the last pick also changed the other label (the paint over
      label when picking the active label, and vice versa), so that a label
      is not painted over itself */
  irisGetMacro(LastPickChangedOtherLabel, bool)

  /** The paint over mode for background used last */
  irisGetMacro(BackgroundDrawOverFilter, DrawOverFilter)

  /** Whether a paint over mode is one of those picked on background */
  static bool IsBackgroundDrawOverFilter(const DrawOverFilter &filter);

  /** The background paint over mode that comes after the given one */
  static DrawOverFilter GetNextBackgroundDrawOverFilter(const DrawOverFilter &filter);

protected:
  LabelPickingModel() {}
  virtual ~LabelPickingModel() {}

  // Remember the background paint over mode when it is set
  void OnDrawOverFilterChange();

  // Remember the last active label that is not the clear label
  void OnDrawingColorLabelChange();

  // Forget the background mode when a new main image is loaded
  void OnMainImageChange();

  GlobalUIModel *m_Parent = nullptr;

  PickResult m_LastPickResult = PICKED_ACTIVE_LABEL;
  LabelType m_LastPickedLabel = 0;
  DrawOverFilter m_LastPickedDrawOverFilter;
  bool m_LastPickChangedOtherLabel = false;

  // The last active label that was not the clear label
  LabelType m_LastNonClearActiveLabel = 0;

  // The background paint over mode used last (all labels to begin with)
  DrawOverFilter m_BackgroundDrawOverFilter;
};

#endif // LABELPICKINGMODEL_H
