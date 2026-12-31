#ifndef ANNOTATIONMODEL_H
#define ANNOTATIONMODEL_H

#include "SliceInteractionModel.h"
#include "PropertyModel.h"
#include "SNAPCommon.h"
#include "IRISException.h"
#include "GlobalState.h"
#include "ImageAnnotationData.h"
#include "TagList.h"
#include "Task.h"

#include <list>
#include <utility>
#include <set>

class GenericSliceModel;


/**
 * @brief The UI model for slice annotation
 */
class AnnotationModel : public SliceInteractionModel
{
public:

  typedef annot::AbstractAnnotation AbstractAnnotation;
  typedef annot::LineSegmentAnnotation LineSegmentAnnotation;
  typedef annot::LandmarkAnnotation LandmarkAnnotation;

  typedef annot::LineSegment LineSegment;

  irisITKObjectMacro(AnnotationModel, SliceInteractionModel)

  // States
  enum UIState {
    UIF_LINE_MODE,
    UIF_LINE_MODE_DRAWING,
    UIF_LANDMARK_MODE,
    UIF_EDITING_MODE,
    UIF_SELECTION_ANY,
    UIF_SELECTION_SINGLE,
    UIF_ANNOTATIONS_EXIST
  };


  FIRES(StateMachineChangeEvent)

  void SetParentModel(GenericSliceModel *model) override;

  /** Get the line drawing state */
  irisGetMacro(FlagDrawingLine, bool)

  /** Get the current line */
  irisGetMacro(CurrentLine, const LineSegment &)

  /** Whether we are moving something now */
  irisIsMacro(MovingSelection)

  /** Model for the landmark annotation text edit */
  irisSimplePropertyAccessMacro(SelectedLandmarkText, std::string)

  /** Model for the landmark annotation text edit */
  irisSimplePropertyAccessMacro(SelectedAnnotationTags, TagList)

  /** Model for the selected annotation color */
  irisSimplePropertyAccessMacro(SelectedAnnotationColor, Vector3ui)

  /** Get the physical length of line segment */
  double GetLineLength(const Vector3d &xSliceA, const Vector3d &xSliceB);

  /** Get the physical length of current line */
  double GetCurrentLineLength();

  /** Get the length of the current line in logical (non-retina) screen pixel units */
  double GetCurrentLineLengthInPixels();

  /** Compute angle between two lines */
  double GetAngleWithCurrentLine(const annot::LineSegmentAnnotation *lsa);

  /** Helper function - get current annotation mode from GlobalState */
  AnnotationMode GetAnnotationMode() const;

  /** Helper function - are we in active annotation mode? */
  bool IsAnnotationModeActive() const;

  /** Helper function - get annotation data from IRISApplication */
  ImageAnnotationData *GetAnnotations() const;

  /** Test if an annotation is visible in this slice */
  bool IsAnnotationVisible(const AbstractAnnotation *annot) const;


  bool ProcessPushEvent(const Vector3d &xSlice, bool shift_mod);

  bool ProcessMoveEvent(const Vector3d &xSlice, bool shift_mod, bool drag);

  bool ProcessReleaseEvent(const Vector3d &xSlice, bool shift_mod);

  bool IsDrawingRuler();

  /** Make an annotation from the line that was drawn. For a text annotation, we
      first ask the user for the text (see UserRequestQueue) */
  void AcceptLine();

  void CancelLine();

  /** The text annotation that was drawn and is waiting for its text, or null. It
      is not in the image yet, but it is shown while the user is asked */
  const LandmarkAnnotation *GetPendingAnnotation() const;

  void SelectAllOnSlice();

  void DeleteSelectedOnSlice();

  // Return a single selected annotation or NULL if no annotation is selected
  AbstractAnnotation *GetSingleSelectedAnnotation() const;

  // Count the number of annotations, optionally filtering to only selected
  // annotations and only visible annotations
  unsigned int GetAnnotationCount(bool filter_selected, bool filter_visible) const;

  void GoToNextAnnotation();
  void GoToPreviousAnnotation();

  bool CheckState(UIState state);

  bool IsHoveringOverAnnotation(const Vector3d &xSlice);

  Vector3d GetAnnotationCenter(const AbstractAnnotation *annot);

  void GetLandmarkArrowPoints(const annot::Landmark &lm, Vector3d &outHeadXSlice, Vector3d &outTailXSlice);



protected:

  AnnotationModel();
  virtual ~AnnotationModel();

  // The mouse. Annotations are drawn, selected and moved with the left button
  bool OnPress(const SlicePointerEvent &ev) override;
  bool OnMove(const SlicePointerEvent &ev) override;
  bool OnRelease(const SlicePointerEvent &ev) override;

  // An open hand over an annotation that can be selected
  void UpdateHoverCursor();

  // Current state for line drawing
  bool m_FlagDrawingLine;
  LineSegment m_CurrentLine;

  // Motion-related variables
  Vector3d m_DragStart, m_DragLast;
  bool m_MovingSelection;
  int m_MovingSelectionHandle;
  annot::AbstractAnnotation *m_MovingSelectionHandleAnnot;

  // Ask for the text of an annotation, and then add it to the image. All the
  // rest is already set, so the user may change the slice, the tool or the
  // color before answering
  Task<> AskForText(SmartPtr<LandmarkAnnotation> lma);

  // The annotation that is waiting for its text, and the main image it is for
  SmartPtr<LandmarkAnnotation> m_PendingAnnotation;
  unsigned long                m_PendingImageId = 0;

  double GetDistanceToLine(const Vector3d &x1, const Vector3d &x2, const Vector3d &point);
  double GetDistanceToLine(LineSegment &line, const Vector3d &point);
  double GetPixelDistanceToAnnotation(const AbstractAnnotation *annot, const Vector3d &point);
  void AdjustAngleToRoundDegree(LineSegment &ls, int n_degrees);
  AbstractAnnotation *GetAnnotationUnderCursor(const Vector3d &xSlice);
  void GoToNextOrPrevAnnotation(int direction);

  annot::AbstractAnnotation *GetSelectedHandleUnderCusror(const Vector3d &xSlice, int &out_handle);

  bool TestPointInClickRadius(const Vector3d &xClickSlice,
                              const Vector3d &xPointSlice,
                              int logical_pixels);

  // Apply move command to annotation handle
  void MoveAnnotationHandle(AbstractAnnotation *ann, int handle, const Vector3d &deltaPhys);

  // Annotations are stored in main image voxel coordinates, while the slice
  // is a slice of the reference space (the active segmentation), which may
  // be a different grid. These helpers relate the two.

  // The main image axis that is closest to the normal of this view. This is
  // the plane assigned to annotations created in this view.
  int GetViewPlaneInMainImage() const;

  // Whether an annotation belongs to the plane of this view
  bool IsAnnotationInViewPlane(const AbstractAnnotation *annot) const;

  // The reference space slice index (as returned by GenericSliceModel::
  // GetSliceIndex) on which an annotation lies in this view
  int GetAnnotationSliceIndex(const AbstractAnnotation *annot) const;

  // Landmark editor: text
  SmartPtr<AbstractSimpleStringProperty> m_SelectedLandmarkTextModel;
  bool GetSelectedLandmarkTextValue(std::string &value);
  void SetSelectedLandmarkTextValue(std::string value);

  // Annotation editor: tags
  SmartPtr<AbstractSimpleTagListProperty> m_SelectedAnnotationTagsModel;
  bool GetSelectedAnnotationTagsValue(TagList &value);
  void SetSelectedAnnotationTagsValue(TagList value);

  // Annotation editor: color
  SmartPtr<AbstractSimpleUIntVec3Property> m_SelectedAnnotationColorModel;
  bool GetSelectedAnnotationColorValue(Vector3ui &value);
  void SetSelectedAnnotationColorValue(Vector3ui value);
};

#endif // ANNOTATIONMODEL_H
