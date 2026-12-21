#ifndef ABSTRACTDLSBACKEND_H
#define ABSTRACTDLSBACKEND_H

#include "SNAPCommon.h"
#include "IRISVectorTypes.h"
#include "IRISException.h"
#include "DLSMask.h"
#include <vector>

class ImageWrapperBase;

/**
  What the AI brush and lasso (DLSInteractionModel) need from a deep learning
  segmentation server.

  The backend only talks to the server: it sends prompts and returns the
  server's masks. What to do with a mask is up to the interaction models. With
  3D models that can restore their state, the AI brush's objects
  (DLSObjectInteractionModel) apply it to the object being worked on, and
  reset or restore the server's state for that object. With other models,
  DLSSimpleInteractionModel paints it with the active label.

  The server works on one object at a time. Its state is the mask so far and
  the prompts that led to it, so the client can put it back to any earlier (or
  later) state of an object with RestoreState(), which is how undo and redo
  are mirrored on the server.

  Masks are sets of voxels of the active segmentation (DLSMask, run-length
  encoded, never full images), and points are voxel indices on its grid.
  DeepLearningSegmentationModel talks to itksnap-dls; the tests use a fake.
  */
class AbstractDLSBackend
{
public:
  /**
    A prompt for the deep learning model: a click, or a scribble or lasso
    drawn as a mask. For a click, the point is where the user clicked. For a
    scribble or lasso, the point is where the drawing started, which the AI
    brush uses to decide which object the prompt is about, but which isn't
    sent to the server. Foreground prompts add to the object, and background
    prompts (e.g., a right click) take away from it.
    */
  struct Prompt
  {
    enum Type { POINT, SCRIBBLE, LASSO };
    Type type = POINT;
    Vector3i point;
    DLSMask mask;
    bool foreground = true;
  };

  /**
    Thrown when the server no longer has our session (servers end sessions
    that haven't been used for a while when they have too many). The caller
    prepares the backend again, which starts a new session, and puts the
    state back before trying again
    */
  class SessionLostException : public IRISException
  {
  public:
    SessionLostException() : IRISException("The deep learning server ended the session") {}
  };

  virtual ~AbstractDLSBackend() {}

  /**
    Make sure the server has a session with the deep learning model
    (model_id) and the image in layer, starting a new one if needed. The other
    calls below work on this session. A 2D model segments the slice shown in
    a slice view (given by its index), and a 3D model doesn't use the view.

    The backend doesn't hold on to the layer after the call, so that an image
    that is unloaded isn't kept in memory.
    */
  virtual void Prepare(const std::string &model_id, ImageWrapperBase *layer, int view) = 0;

  /**
    A number that changes whenever the server's state for the object changes
    or may have been lost (a new session, a new image, or any of the calls
    below). A caller remembers the number from after it last set the state,
    and if it is different later, something else changed the state in the
    meantime, and the caller has to put it back
    */
  virtual unsigned long GetStateGeneration() const = 0;

  /**
    Run a prompt on the current object, and return the server's mask after
    it. The mask's image region (DLSMask::GetImageRegion) is the part of the
    segmentation the deep learning model segmented: all of it for a 3D model,
    and for a 2D model, the slice of the session
    */
  virtual DLSMask Interact(const Prompt &prompt) = 0;

  /** Start a new, empty object */
  virtual void Reset() = 0;

  /**
    Put the server in the state it had after some prompts: the mask after them
    (maybe empty) and the prompts themselves, in the order they were made.
    With no prompts, this starts an object from the mask
    */
  virtual void RestoreState(const DLSMask &mask, const std::vector<Prompt> &prompts) = 0;
};

#endif // ABSTRACTDLSBACKEND_H
