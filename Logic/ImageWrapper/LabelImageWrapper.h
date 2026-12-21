#ifndef LABELIMAGEWRAPPER_H
#define LABELIMAGEWRAPPER_H

#include "ImageWrapperTraits.h"
#include "ScalarImageWrapper.h"
#include <memory>

template <typename TPixel> class UndoDataManager;
template <typename TPixel> class UndoDataManagerCommit;
template <typename TPixel> class UndoDelta;
class UndoCommitPayload;
class SegmentationUpdateIterator;

class LabelImageWrapper : public ScalarImageWrapper<LabelImageWrapperTraits>
{
public:

  // Standard ITK business
  typedef LabelImageWrapper                                               Self;
  typedef ScalarImageWrapper<LabelImageWrapperTraits>               Superclass;
  typedef SmartPtr<Self>                                               Pointer;
  typedef SmartPtr<const Self>                                    ConstPointer;
  itkTypeMacro(LabelImageWrapper, ImageWrapper)
  itkNewMacro(Self)

  // Image Types
  typedef Superclass::ImageBaseType                              ImageBaseType;
  typedef Superclass::ImageType                                      ImageType;
  typedef Superclass::ImagePointer                                ImagePointer;
  typedef Superclass::PixelType                                      PixelType;
  typedef Superclass::ITKTransformType                        ITKTransformType;

  // Undo manager typedefs
  typedef UndoDataManager<PixelType>       UndoManagerType;
  typedef UndoDelta<PixelType>             UndoManagerDelta;
  typedef UndoDataManagerCommit<PixelType> UndoDataManagerCommitType;

  // We are friends with the SegmentationUpdateIterator
  friend class SegmentationUpdateIterator;

  /**
   * We override the SetImage method to reset the undo manager when an image is
   * assigned to the segmentation.
   */
  virtual void UpdateWrappedImages(Image4DType *image_4d,
                                   ImageBaseType *refSpace = NULL,
                                   ITKTransformType *tran = NULL) override;

  /**
   * Store an intermediate delta without committing it as an undo point
   * Multiple deltas can be stored and then committed with StoreUndoPoint()
   */
  void StoreIntermediateUndoDelta(UndoManagerDelta *delta);

  /**
   * Store an undo point. The first parameter is the description of the
   * update, and the second parameter is the delta to be applied. The delta
   * can be NULL. All deltas previously submitted with StoreIntermediateUndoDelta
   * and the delta passed in to this method will be commited to this undo point.
   * Returns false if the deltas contain no changes, in which case no undo
   * point is created. An undo point with a payload is created even then; the
   * payload is called after the deltas are undone and redone.
   */
  bool StoreUndoPoint(const char *text, UndoManagerDelta *delta = NULL,
                      std::shared_ptr<UndoCommitPayload> payload = nullptr);

  /** Clear all undo points */
  void ClearUndoPoints();

  /** Clear all undo points */
  void ClearUndoPointsForAllTimePoints();

  /** Check whether undo is possible */
  bool IsUndoPossible();

  /** Check whether undo is possible */
  bool IsRedoPossible();

  /** Undo (revert to last stored undo point) */
  void Undo();

  /** Redo (undo the undo) */
  void Redo();

  /** Get the undo manager */
  const UndoManagerType *GetUndoManager() const;

  /**
   * The AI brush's objects. For each voxel, the id of the AI object that made
   * it, or 0. The images are only made when the AI brush first needs them, so
   * that segmentations that don't use it pay nothing for them, and they are
   * dropped when the segmentation image is replaced, or when the AI brush
   * forgets its objects (DropObjectIds). An object id only counts
   * while the voxel still has the object's label, so other tools don't need
   * to keep them up to date. Object ids are 32 bit, since they are never
   * reused and a long session could make more than 65535 objects. The images
   * are run-length encoded, so this costs little memory.
   */
  typedef unsigned int                     ObjectIdType;
  typedef RLEImage<ObjectIdType>           ObjectIdImageType;
  typedef UndoDelta<ObjectIdType>          ObjectIdDelta;

  /** The object ids for the current time point, or nullptr if there are none */
  ObjectIdImageType *GetObjectIdImage();

  /** The object ids for the current time point, made (all 0) if needed */
  ObjectIdImageType *GetOrCreateObjectIdImage();

  /** Whether there are object ids for any time point */
  bool HasObjectIds() const;

  /** Forget all the object ids */
  void DropObjectIds();

  /**
   * Apply a delta (differences, encoded like the label deltas) to the object
   * ids of a time point: forward to redo a change, backward to undo it
   */
  void ApplyObjectIdDelta(unsigned int time_point, ObjectIdDelta *delta, bool forward);

  /** This is not used by the undo system itself, but uses the undo code to
   * store the contents of the image as an undo delta object, which can then
   * be stored in memory compactly. The caller is responsible for deleting the
   * array created in this call. */
  UndoManagerDelta *CompressImage() const;

  /**
   * Return type for GenerateImageForRedo
   */
  struct GenerateImageForUndoRedoResult
  {
    unsigned int n_other, n_background, n_foreground;
  };

  /**
   * Given an empty segmentation image, apply deltas from an redo commit to this
   * image, basically generating a segmentation corresponding just to the commit
   */
  GenerateImageForUndoRedoResult GenerateImageForRedo(const UndoDataManagerCommitType &commit,
                                                      ImageType                   *image,
                                                      LabelType                    activeLabel);

protected:

  LabelImageWrapper();
  ~LabelImageWrapper();

  // Undo data manager, stores 'deltas', i.e., differences between states of the segmentation
  // image. These deltas are compressed, allowing us to store a bunch of
  // undo steps with little cost in performance or memory. We currently associate each time
  // point with its own undo manager
  std::vector<UndoManagerType *> m_TimePointUndoManagers;

  // The AI brush's object ids for each time point; null until needed
  std::vector<SmartPtr<ObjectIdImageType>> m_TimePointObjectIds;

  // Apply the RLEs of a delta to an image, adding them or subtracting them
  template <class TImage>
  static void ApplyDelta(TImage *image, UndoDelta<typename TImage::PixelType> *delta, bool forward);
};

#endif // LABELIMAGEWRAPPER_H
