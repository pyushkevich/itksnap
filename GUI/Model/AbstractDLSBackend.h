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

  With 3D models that can restore their state, the AI brush's objects
  (DLSObjectInteractionModel) need prompts on the object being worked on, and
  resetting or restoring the server's state for that object. Other models
  (DLSSimpleInteractionModel) only need PerformSimpleInteraction().

  The server works on one object at a time. Its state is the mask so far and
  the prompts that led to it, so the client can put it back to any earlier (or
  later) state of an object with RestoreState(), which is how undo and redo
  are mirrored on the server.

  Masks are sets of voxels of the active segmentation (DLSMask, run-length
  encoded, never full images), and points are voxel indices on its grid. DeepLearningSegmentationModel talks
  to itksnap-dls; the tests use a fake.
  */
class AbstractDLSBackend
{
public:
  /** A prompt: a point, or a scribble or lasso drawn as a mask */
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

  /** Set the deep learning model to use and the image it segments */
  virtual void SetContext(const std::string &model_id, ImageWrapperBase *layer) = 0;

  /**
    Run a prompt the way the AI brush did before objects, and apply the
    result: the server keeps its own state, and the result replaces the
    voxels of the active label, with an undo point. 2D models segment the
    slice of the given axis (slice view). Returns whether the segmentation
    changed
    */
  virtual bool PerformSimpleInteraction(const Prompt &prompt, int axis) = 0;

  /** Make sure the server has a session with the image to segment */
  virtual void Prepare() = 0;

  /**
    A number that changes whenever the server may have lost the state of the
    object (a new session, a new image, an interaction we didn't make). The
    caller remembers the number from when it last set the state, and puts the
    state back if it changed
    */
  virtual unsigned long GetStateGeneration() const = 0;

  /** Run a prompt on the current object, and return the server's mask after it */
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
