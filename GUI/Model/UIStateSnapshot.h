#ifndef UISTATESNAPSHOT_H
#define UISTATESNAPSHOT_H

#include "SNAPCommon.h"
#include "GlobalState.h"
#include <vector>

class IRISApplication;

/**
  Remembers what the user was looking at when we asked them something, to tell
  if it is still the same when they answer. For example, a question about the
  segmentation makes no sense after the image was closed.
  */
class UIStateSnapshot
{
public:
  // The things that a question can depend on
  enum Part
  {
    NOTHING = 0,
    MAIN_IMAGE = 1,    // the same main image is loaded
    LAYERS = 2,        // no layers were added or removed
    SEGMENTATION = 4,  // the same segmentation is selected, with the same voxels
    TIME_POINT = 8,
    CURSOR = 16,
    TOOL = 32,
    ACTIVE_LABEL = 64
  };

  explicit UIStateSnapshot(IRISApplication *driver);

  // Which of the parts are different in the other snapshot
  int GetChanges(const UIStateSnapshot &other) const;

private:
  unsigned long              m_MainImage = 0;
  std::vector<unsigned long> m_Layers;
  unsigned long              m_Segmentation = 0, m_SegmentationTime = 0;
  unsigned int               m_TimePoint = 0;
  Vector3i                   m_Cursor;
  ToolbarModeType            m_Tool;
  LabelType                  m_ActiveLabel;
};

#endif // UISTATESNAPSHOT_H
