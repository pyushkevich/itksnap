#ifndef THUMBNAILINTERACTIONMODEL_H
#define THUMBNAILINTERACTIONMODEL_H

#include "SliceInteractionModel.h"

class OrthogonalSliceCursorNavigationModel;

/**
  The mouse over the thumbnails of a slice view, whatever tool is selected. A
  click on the thumbnail of a layer selects the layer, and dragging in the zoom
  thumbnail pans the view. This also keeps track of which layer the mouse is
  over (GenericSliceModel::GetHoveredImageLayerId), without using those events,
  so that the other modes get them too.
  */
class ThumbnailInteractionModel : public SliceInteractionModel
{
public:
  irisITKObjectMacro(ThumbnailInteractionModel, SliceInteractionModel)

  /** Set the model that does the panning. This also sets the parent model */
  void SetNavigationModel(OrthogonalSliceCursorNavigationModel *model);

protected:
  ThumbnailInteractionModel() {}
  virtual ~ThumbnailInteractionModel();

  bool OnPress(const SlicePointerEvent &ev) override;
  bool OnMove(const SlicePointerEvent &ev) override;
  bool OnRelease(const SlicePointerEvent &ev) override;
  bool OnLeave(const SlicePointerEvent &ev) override;

  // Forget which layer the mouse is over, until it moves again. This is also
  // called when another layer is selected, since the layout changes
  void ClearHoveredLayer();

  OrthogonalSliceCursorNavigationModel *m_Model = nullptr;

  // Whether we are dragging in the zoom thumbnail
  bool m_Panning = false;

  // What we listen to, and the tag of our observer on it
  SmartPtr<itk::Object> m_SelectedLayer;
  unsigned long         m_SelectedLayerTag = 0;
};

#endif // THUMBNAILINTERACTIONMODEL_H
