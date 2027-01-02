#ifndef SLICEINTERACTIONCOORDINATOR_H
#define SLICEINTERACTIONCOORDINATOR_H

#include "AbstractModel.h"
#include "GlobalState.h"
#include "SliceInteractionModel.h"
#include <map>

class GlobalUIModel;

/**
  Passes the mouse, trackpad and key events of one slice view to the interaction
  modes. The thumbnails get each event first, then the mode of the tool that is
  selected in the toolbar, and then the crosshairs, which are the fallback for
  all other modes. The first mode that uses an event keeps it.

  The view sends its events here, and listens to MouseCursorChangeEvent and
  InteractionWarningEvent (see SliceInteractionModel) for what to show.
  */
class SliceInteractionCoordinator : public AbstractModel
{
public:
  irisITKObjectMacro(SliceInteractionCoordinator, AbstractModel)

  typedef SliceInteractionModel::MouseCursorChangeEvent MouseCursorChangeEvent;
  typedef SliceInteractionModel::InteractionWarningEvent InteractionWarningEvent;

  FIRES(MouseCursorChangeEvent)
  FIRES(InteractionWarningEvent)

  /** Set the parent model */
  void SetParentModel(GlobalUIModel *parent);

  /** Set the mode for the thumbnails, or null for none */
  void SetThumbnailMode(SliceInteractionModel *mode);

  /** Get the mode for the thumbnails, which may be null */
  SliceInteractionModel *GetThumbnailMode() const { return m_Thumbnail.mode; }

  /** Set the mode for a tool in the toolbar, or null for none. The one for
      CROSSHAIRS_MODE is also the fallback for the others */
  void SetMode(ToolbarModeType tool, SliceInteractionModel *mode);

  /** Get the mode for a tool, which may be null */
  SliceInteractionModel *GetMode(ToolbarModeType tool) const;

  /** Get the mode for the tool that is selected in the toolbar */
  SliceInteractionModel *GetActiveMode() const;

  /** Pass an event to the modes. Returns true if one of them used it */
  bool ProcessEvent(const SlicePointerEvent &ev);

  /** Pass a key to the modes. Returns true if one of them used it */
  bool ProcessKeyEvent(const SliceKeyEvent &ev);

  /** Tell the modes which modifier keys are down, when a key goes up or down */
  void ProcessModifiers(int modifiers);

  /** The mouse cursor to show, which is up to the active mode */
  SliceMouseCursor GetMouseCursor() const;

  /** The last warning from any of the modes */
  const IRISWarning &GetLastWarning() const { return m_LastWarning; }

protected:
  SliceInteractionCoordinator() {}
  virtual ~SliceInteractionCoordinator();

  // A mode, and the tags of our observers on it
  struct Slot
  {
    SmartPtr<SliceInteractionModel> mode;
    unsigned long                   cursor_tag = 0, warning_tag = 0;
  };

  // Call a function on the modes in order, until it returns true for one
  template <class TFunction> bool PassAlong(TFunction f);

  // Put a mode in a slot, in place of the one that was there
  void Assign(Slot &slot, SliceInteractionModel *mode);

  // Called when a mode wants another mouse cursor, or has a warning
  void OnModeEvent(itk::Object *source, const itk::EventObject &event);

  GlobalUIModel                  *m_ParentModel = nullptr;
  Slot                            m_Thumbnail;
  std::map<ToolbarModeType, Slot> m_Modes;
  IRISWarning                     m_LastWarning;
};

#endif // SLICEINTERACTIONCOORDINATOR_H
