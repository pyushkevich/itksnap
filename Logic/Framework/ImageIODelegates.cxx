#include "ImageIODelegates.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "HistoryManager.h"
#include "IRISImageData.h"
#include "ImageWrapperTraits.h"
#include <itkImageIOBase.h>
#include <itkImageBase.h>
#include <itksys/SystemTools.hxx>
#include <cmath>
#include <limits>


/* =============================
   Abstract Classes
   ============================= */

void LoadAnatomicImageDelegate
::ValidateHeader(GuidedNativeImageIO *io, IRISWarningList &wl)
{
  typedef itk::ImageIOBase IOB;

  itk::IOComponentEnum ct = io->GetComponentTypeInNativeImage();
  if(ct != IOB::UCHAR &&
     ct != IOB::CHAR &&
     ct != IOB::USHORT &&
     ct != IOB::SHORT &&
     ct != IOB::FLOAT)
    {
    std::ostringstream oss;
    oss << ct;
    wl.push_back(
          IRISWarning(
            "Warning: Possible Loss of Precision."
            "The file you opened represents image data using the '%s' data type, "
            "but ITK-SNAP only supports 16-bit integer and 32-bit floating point data types. "
            "Intensity values reported in ITK-SNAP may differ from the "
            "actual values in the image.", oss.str().c_str()));
    }

  // A DICOM series whose positions hold different numbers of images (#202)
  if(io->IsDICOMNonUniformImagesPerPosition())
    {
    wl.push_back(
          IRISWarning(
            "Warning: Uneven DICOM Series."
            "This DICOM series has %d images at %d slice positions, but not the same "
            "number of images at every position. This can happen when a series that "
            "repeats each slice (e.g., perfusion or multi-echo) has a missing or "
            "extra image. The images were stacked one per slice in file name order, "
            "so the image may have repeated, missing or out-of-order slices.",
            io->GetDICOMNumberOfImages(), io->GetDICOMNumberOfPositions()));
    }
}


/* =============================
   MAIN Image
   ============================= */
void
LoadMainImageDelegate
::UnloadCurrentImage()
{
  m_Driver->UnloadMainImage();
}

ImageWrapperBase *LoadMainImageDelegate::UpdateApplicationWithImage(GuidedNativeImageIO *io)
{
  // Update the IRIS driver
  m_Driver->UpdateIRISMainImage(io, this->GetMetaDataRegistry());

  // Return the main image
  return m_Driver->GetIRISImageData()->GetMain();
}

LoadMainImageDelegate::LoadMainImageDelegate()
{
  this->m_HistoryName = "AnatomicImage";
  this->m_DisplayName = ImageIODisplayName::MAIN;
}

void
LoadMainImageDelegate
::ConfigureImageIO(GuidedNativeImageIO *io)
{
  if (m_Load4DAsMultiComponent)
    io->SetLoad4DAsMultiComponent(true);
  else if (m_LoadMultiComponentAs4D)
    io->SetLoadMultiComponentAs4D(true);
}


/* =============================
   OVERLAY Image
   ============================= */

void
LoadOverlayImageDelegate
::UnloadCurrentImage()
{
  // TODO: what do we do here? Are we always adding an overlay? What about
  // on an undo in a wizard?
}

ImageWrapperBase *LoadOverlayImageDelegate::UpdateApplicationWithImage(GuidedNativeImageIO *io)
{
  // Load the overlay
  m_Driver->AddIRISOverlayImage(io, this->GetMetaDataRegistry());

  // Return it
  return m_Driver->GetIRISImageData()->GetLastOverlay();
}


void
LoadOverlayImageDelegate
::ValidateHeader(GuidedNativeImageIO *io, IRISWarningList &wl)
{
  // Do the parent's check
  LoadAnatomicImageDelegate::ValidateHeader(io, wl);
}

LoadOverlayImageDelegate::LoadOverlayImageDelegate()
{
  this->m_HistoryName = "AnatomicImage";
  this->m_DisplayName = ImageIODisplayName::OVERLAY;
}

/* =============================
   SEGMENTATION Image
   ============================= */

void
LoadSegmentationImageDelegate
::ValidateHeader(GuidedNativeImageIO *io, IRISWarningList &wl)
{
  GenericImageData *id = m_Driver->GetCurrentImageData();

  // Get the dimensions of the main image
  unsigned int ntMain =  id->GetNumberOfTimePoints();

  // Get the dimensions of the segmentation
  Vector4ui szSeg4D = io->GetDimensionsOfNativeImage();
  unsigned int ntSeg = szSeg4D[3];

  // Begining in version 4.6 (2026), the dimensions of the main image
  // and segmentation are no longer required to be the same. Loading a
  // segmentation that is different dimensions or orientation than the
  // main image will simply result in the segmentation's geometry being
  // used as reference geometry for all images, including the main

  // The number of components must also match
  if(io->GetNumberOfComponentsInNativeImage() != 1)
    {
    throw IRISException("Error: Multicomponent Image. "
                        "The segmentation image has multiple (%d) components, "
                        "but only one component is supported by ITK-SNAP.",
                        io->GetNumberOfComponentsInNativeImage());
    }
  
  // The number of timepoints must also match
  if(ntMain != ntSeg)
    {
    if(ntSeg > 1)
      {
      // Nothing can be done
      throw IRISException("Error: Mismatched number of time points. "
                          "The number of time points (%d) in the segmentation image "
                          "does not match the number of time points (%d) in the main image. "
                          "Images must have the same number of time points.",
                          ntSeg, ntMain);
      }
    else
      {
      // Just issue a warning and proceed
      wl.push_back(IRISWarning(
                     "Warning: Mismatched number of time points."
                     "The main image has %d time points but the segmentation image has only one time point. "
                     "The current time point in the segmentation has been replaced by the image you are loading. ", ntMain));
      }
    }
}

// Check a single time point segmentation that is loaded into the current time
// point of an existing (4D) segmentation layer
static void
ValidateImageForTimePoint(itk::ImageBase<4> *native, itk::ImageBase<3> *target, IRISWarningList &wl)
{
  auto sz_native = native->GetLargestPossibleRegion().GetSize();
  auto sz_target = target->GetLargestPossibleRegion().GetSize();
  for (unsigned int i = 0; i < 3; i++)
  {
    if (sz_native[i] != sz_target[i])
      throw IRISException("Error: Mismatched dimensions. "
                          "The segmentation image you loaded has a single time point, so it "
                          "replaces the current time point of the selected segmentation. Its "
                          "dimensions (%d x %d x %d) must match those of the selected "
                          "segmentation (%d x %d x %d).",
                          (int)sz_native[0], (int)sz_native[1], (int)sz_native[2],
                          (int)sz_target[0], (int)sz_target[1], (int)sz_target[2]);
  }

  bool match = true;
  for (unsigned int i = 0; i < 3; i++)
  {
    if (fabs(native->GetSpacing()[i] - target->GetSpacing()[i]) > 1.0e-6 * target->GetSpacing()[i] ||
        fabs(native->GetOrigin()[i] - target->GetOrigin()[i]) > 1.0e-4)
      match = false;
    for (unsigned int j = 0; j < 3; j++)
      if (fabs(native->GetDirection()(i, j) - target->GetDirection()(i, j)) > 1.0e-4)
        match = false;
  }

  if (!match)
    wl.push_back(
      IRISWarning("Warning: Header Mismatch."
                  "The segmentation image you loaded has a single time point, so it replaces the "
                  "current time point of the selected segmentation. It has the same dimensions, "
                  "but a different spacing, origin or orientation. Its voxels have been placed "
                  "on the grid of the selected segmentation, and its own header was ignored."));
}

void
LoadSegmentationImageDelegate ::ValidateImage(GuidedNativeImageIO *io, IRISWarningList &wl)
{
  // Get the two images to compare
  GenericImageData  *id = m_Driver->GetCurrentImageData();
  itk::ImageBase<4> *main = id->GetMain()->GetImage4DBase();
  itk::ImageBase<4> *native = io->GetNativeImage();

  // A single time point loaded into a 4D workspace replaces the current time
  // point of the selected segmentation, voxel for voxel. It must match the
  // size of that segmentation (not of the main image), and its own header is
  // not used.
  LabelImageWrapper *target_seg = m_Driver->GetSelectedSegmentationLayer();
  if (!m_Driver->IsSnakeModeActive() && id->GetNumberOfTimePoints() > 1 &&
      native->GetLargestPossibleRegion().GetSize()[3] == 1 && target_seg)
  {
    ValidateImageForTimePoint(native, target_seg->GetImageBase(), wl);
    return;
  }

  // Check the header properties
  // Check if there is a discrepancy in the header fields. This will not
  // preclude the user from loading the image, but it will generate a
  // warning, hopefully leading users to adopt more flexible file formats
  bool match_size = true, match_spacing = true, match_origin = true, match_direction = true;

  for (unsigned int i = 0; i < 3; i++)
  {
    if (main->GetLargestPossibleRegion().GetSize()[i] !=
        native->GetLargestPossibleRegion().GetSize()[i])
      match_size = false;

    if (main->GetSpacing()[i] != native->GetSpacing()[i])
      match_spacing = false;

    if (main->GetOrigin()[i] != native->GetOrigin()[i])
      match_origin = false;

    for (size_t j = 0; j < 3; j++)
    {
      double diff = fabs(main->GetDirection()(i, j) - native->GetDirection()(i, j));
      if (diff > 1.0e-4)
        match_direction = false;
    }
  }

  if (match_size && (!match_spacing || !match_origin || !match_direction))
  {
    // Come up with a warning message
    std::string object, verb;
    if (!match_spacing && !match_origin && !match_direction)
    {
      object = "spacing, origin and orientation";
    }
    else if (!match_spacing && !match_origin)
    {
      object = "spacing and origin";
    }
    else if (!match_spacing && !match_direction)
    {
      object = "spacing and orientation";
    }
    else if (!match_origin && !match_direction)
    {
      object = "origin and orientation";
    }
    else if (!match_spacing)
    {
      object = "spacing";
    }
    else if (!match_direction)
    {
      object = "orientation";
    }
    else if (!match_origin)
    {
      object = "origin";
    }

    // Create an alert box
    wl.push_back(
      IRISWarning("Warning: Header Mismatch."
                  "The segmentation image you loaded has the same dimensions as the main "
                  "image, but different %s. Earlier ITK-SNAP versions would have modified "
                  "the segmentation to match the main image. Since version 4.6, the properties "
                  "of the segmentation image are preserved. If the header of the segmentation "
                  "image is incorrect, you may see misalignment between the main image and the "
                  "segmentation. You can correct this outside of ITK-SNAP, for example using "
                  "the c3d -copy-transform command.",
                  object.c_str()));
  }

  // Check whether the image and segmentation overlap at all, and warn if not.
  // The box covered by the segmentation's voxels is mapped into the main image
  // voxel space, and its bounding box is compared with the main image's box.
  // For oblique images, the bounding box is larger than the segmentation, so
  // this only warns when there is clearly no overlap.
  const auto &rgn_main = main->GetLargestPossibleRegion();
  const auto &rgn_seg = native->GetLargestPossibleRegion();
  double bb_lo[3], bb_hi[3];
  for (unsigned int d = 0; d < 3; d++)
  {
    bb_lo[d] = std::numeric_limits<double>::max();
    bb_hi[d] = -std::numeric_limits<double>::max();
  }

  for (unsigned int corner = 0; corner < 8; corner++)
  {
    itk::ContinuousIndex<double, 4> cix_seg, cix_main;
    for (unsigned int d = 0; d < 3; d++)
    {
      cix_seg[d] = rgn_seg.GetIndex(d) - 0.5 + ((corner & (1 << d)) ? rgn_seg.GetSize(d) : 0);
    }
    cix_seg[3] = rgn_seg.GetIndex(3);

    itk::Point<double, 4> pt;
    native->TransformContinuousIndexToPhysicalPoint(cix_seg, pt);
    main->TransformPhysicalPointToContinuousIndex(pt, cix_main);
    for (unsigned int d = 0; d < 3; d++)
    {
      bb_lo[d] = std::min(bb_lo[d], cix_main[d]);
      bb_hi[d] = std::max(bb_hi[d], cix_main[d]);
    }
  }

  bool overlap = true;
  for (unsigned int d = 0; d < 3; d++)
  {
    double main_lo = rgn_main.GetIndex(d) - 0.5;
    double main_hi = rgn_main.GetIndex(d) + rgn_main.GetSize(d) - 0.5;
    if (bb_hi[d] <= main_lo || bb_lo[d] >= main_hi)
      overlap = false;
  }

  if (!overlap)
  {
    wl.push_back(
      IRISWarning("Warning: Segmentation and main image do not overlap."
                  "The segmentation image you loaded does not overlap with the main image. "
                  "You may have loaded the wrong segmentation image, or the header of the "
                  "segmentation image may be incorrect. You can correct this outside of "
                  "ITK-SNAP, for example using the c3d -copy-transform command."));
  }
}

ImageWrapperBase *LoadSegmentationImageDelegate::UpdateApplicationWithImage(GuidedNativeImageIO *io)
{
  if(m_Driver->IsSnakeModeActive())
    return m_Driver->UpdateSNAPSegmentationImage(io);
  else
    return m_Driver->UpdateIRISSegmentationImage(io, this->GetMetaDataRegistry(), m_AdditiveMode);
}

LoadSegmentationImageDelegate::LoadSegmentationImageDelegate()
{
  this->m_HistoryName = "LabelImage";
  this->m_DisplayName = ImageIODisplayName::SEGMENTATION;
  this->m_AdditiveMode = false;
}

void
LoadSegmentationImageDelegate
::UnloadCurrentImage()
{
  // It is unnecessary to unload the current segmentation image, because that
  // just will reinitialize it with zeros. It's safe to just do nothing.
}

bool
LoadSegmentationImageDelegate ::CanLoadOverwriteUnsavedChanges(GuidedNativeImageIO *io,
                                                               std::string          filename)
{
  auto nt = m_Driver->GetNumberOfTimePoints();

  // for 4d workspace
  if (nt > 1)
  {
    // A 4D image replaces all time points, a 3D image only the current one.
    // Only unsaved changes can be lost, and the incoming image only matters
    // when they are all in other time points
    auto layer = m_Driver->GetSelectedSegmentationLayer();
    auto crntTP = m_Driver->GetCursorTimePoint();
    if (!layer->HasUnsavedChanges())
      return false;
    if (layer->HasUnsavedChanges(crntTP))
      return true;

    // Reading the header of a remote image would mean downloading it here and
    // again when it is loaded, so assume that it may be 4D. A folder (of DICOM
    // files) has no header to read; the series is chosen later in the wizard
    if (IsRemoteImageURL(filename) || itksys::SystemTools::FileIsDirectory(filename))
      return true;

    // The changes are lost if the incoming image is 4D
    auto header = io->PeekHeader(filename);
    return header->GetNumberOfDimensions() > 3;
  }

  return false;
}


void
DefaultSaveImageDelegate::Initialize(
    IRISApplication *driver,
    ImageWrapperBase *wrapper,
    const std::string &histname,
    bool trackInLocalHistory)
{
  AbstractSaveImageDelegate::Initialize(driver);
  m_Wrapper = wrapper;
  m_Track = trackInLocalHistory;
  this->AddHistoryName(histname);
}

void DefaultSaveImageDelegate::AddHistoryName(const std::string &histname)
{
  m_HistoryNames.push_back(histname);
}

const char *DefaultSaveImageDelegate::GetHistoryName()
{
  return m_HistoryNames.front().c_str();
}

void DefaultSaveImageDelegate
::ValidateBeforeSaving(
    const std::string &fname, GuidedNativeImageIO *io, IRISWarningList &wl)
{
}


void DefaultSaveImageDelegate
::SaveImage(const std::string &fname, GuidedNativeImageIO *io,
            Registry &reg, IRISWarningList &wl)
{
  m_SaveSuccessful = false;
  if (IsRemoteImageURL(fname))
    {
    // Write a local copy and upload it. The image only counts as saved
    // once the upload has succeeded.
    SaveRemoteFile(fname, m_Driver->GetRemoteIOContext(),
                   [this, &reg](const std::string &local_file) {
                     m_Wrapper->WriteImageFile(local_file.c_str(), reg);
                   });
    m_Wrapper->MarkAsSaved();
    m_Wrapper->SetRemoteURL(fname);
    }
  else
    {
    m_Wrapper->WriteToFile(fname.c_str(), reg);

    // The layer now comes from a local file, not from its original URL
    m_Wrapper->SetRemoteURL(std::string());
    }
  m_SaveSuccessful = true;

  m_Wrapper->SetFileName(fname);
  for(std::list<std::string>::const_iterator it = m_HistoryNames.begin();
      it != m_HistoryNames.end(); ++it)
    {
    m_Driver->GetHistoryManager()->UpdateHistory(*it, fname, m_Track);
    }
}

const char *DefaultSaveImageDelegate::GetCurrentFilename()
{
  return m_Wrapper->GetFileName();
}


/* =============================
   AbstractReloadImageDelegate
   ============================= */
void
AbstractReloadWrapperDelegate
::ValidateHeader(IRISWarningList &wl)
{
  Registry dummyReg;
  m_IO->ReadNativeImageHeader(m_Filename.c_str(), dummyReg, nullptr);
  auto headerFile = m_IO->GetIOBase();

  auto imageNative = m_Wrapper->GetImage4DBase();

  // compare dimension, spacing, origin and direction
  auto regNative = imageNative->GetLargestPossibleRegion();
  auto dimNative = regNative.GetSize();

  // Check the header properties
  // Check if there is a discrepancy in the header fields.
  bool match_spacing = true, match_origin = true, match_direction = true, match_dimension = true;

  auto ndimFile = headerFile->GetNumberOfDimensions();
  // Every axis has to match, not just the last one. GetDirection(i) of the
  // IO is the direction of axis i, i.e., column i of the image's matrix
  for(unsigned int i = 0; i < (ndimFile < 4 ? ndimFile : 4); i++)
    {
    match_spacing &= (headerFile->GetSpacing(i) == imageNative->GetSpacing()[i]);
    match_origin &= (headerFile->GetOrigin(i) == imageNative->GetOrigin()[i]);
    match_dimension &= (headerFile->GetDimensions(i) == dimNative[i]);

    for(size_t j = 0; j < (ndimFile < 4 ? ndimFile : 4); j++)
      {
      double diff = fabs(headerFile->GetDirection(i)[j] - imageNative->GetDirection()(j,i));
      match_direction &= (diff <= 1.0e-4);
      }
    }

  if(!match_spacing || !match_origin || !match_direction || ! match_dimension)
    {
    std::ostringstream oss;
    oss << "Following header elements mismatch between header of the file and the "
        << "image header currently open in ITK-SNAP: ("
        << (match_spacing ? "" : "spacing ")
        << (match_origin ? "" : "origin ")
        << (match_direction ? "" : "direction ")
        << (match_dimension ? "" : "dimension")
        << "). Image cannot be reloaded from the file!";
    // Create an alert box
    throw IRISException("Validation failed during image file reload: %s", oss.str().c_str());
    }
}


/* =============================
   RELOAD anatomic wrapper
   ============================= */


void
ReloadAnatomicWrapperDelegate
::UpdateWrapper()
{
  m_IO->ReadNativeImageData();

  // this logic tracks GenericImageData::CreateAnatomicWrapper
  switch(m_IO->GetComponentTypeInNativeImage())
    {
    case itk::IOComponentEnum::UCHAR:  UpdateWrapperInternal<unsigned char>(); break;
    case itk::IOComponentEnum::CHAR:   UpdateWrapperInternal<char>(); break;
    case itk::IOComponentEnum::USHORT: UpdateWrapperInternal<unsigned short>(); break;
    case itk::IOComponentEnum::SHORT:  UpdateWrapperInternal<short>(); break;
    default: UpdateWrapperInternal<float>(); break;
    }
}

template<typename TPixel>
void
ReloadAnatomicWrapperDelegate
::UpdateWrapperInternal()
{
  if (m_IO->GetNumberOfComponentsInNativeImage() > 1)
    UpdateWrapperWithTraits<AnatomicImageWrapperTraits<TPixel>>();
  else
    UpdateWrapperWithTraits<AnatomicScalarImageWrapperTraits<TPixel>>();
}

template<typename TTraits>
void
ReloadAnatomicWrapperDelegate
::UpdateWrapperWithTraits()
{
  using WrapperType = typename TTraits::WrapperType;
  using Image4DType = typename WrapperType::Image4DType;

  RescaleNativeImageToIntegralType<Image4DType> rescaler;
  typename Image4DType::Pointer image4d = rescaler(m_IO);

  auto *aw = dynamic_cast<WrapperType*>(m_Wrapper.GetPointer());

  if (!aw)
    {
    std::ostringstream oss;
    oss << "Cannot cast wrapper to: \""
        << typeid(WrapperType).name() << "\"";
    throw IRISException("Error reloading image from file: %s", oss.str().c_str());
    }

  // Maintain the reference space and transform when reloading an image
  auto *old_tform = aw->GetITKTransform();
  auto *old_refspace = aw->GetReferenceSpace();
  if(old_refspace == aw->GetImageBase())
    old_refspace = nullptr;
  aw->SetImage4D(image4d,
                 old_refspace,
                 const_cast<typename WrapperType::ITKTransformType *>(old_tform));

  // TODO: if the main image changed dimensions, the dimensions of the segmentation image
  // will not automatically update; the segmentation may end up no longer matched to the
  // main image. This is technically ok, but should we alert the user? And if the
  // segmentation was empty, we should definitely make a new empty segmentation
  m_Driver->SetCursorPosition(m_Driver->GetCursorPosition(), true);
  m_Driver->InvokeEvent(LayerChangeEvent()); // important, to trigger renderer rebuild assemblies
}



/* =============================
   RELOAD segmentation wrapper
   ============================= */

void
ReloadSegmentationWrapperDelegate
::UpdateWrapper()
{
  m_IO->ReadNativeImageData();
  auto cursor = m_Driver->GetCurrentImageData()->GetCursorPositionRAS();

  auto labelWrapper = dynamic_cast<LabelImageWrapper*>(m_Wrapper.GetPointer());
  if (!labelWrapper)
    {
    throw IRISException("Error reloading segmentation from file: Error casting to LabelIamgeWrapper!");
    }


  auto labelImage = m_Driver->GetIRISImageData()->CompressSegmentation(m_IO);

  // If this is the active segmentation, the other layers refer to its image as
  // their reference space through weak pointers. Keep the old image alive until
  // they have been pointed at the new one, or they would read freed memory.
  SmartPtr<itk::ImageBase<3>> old_image = labelWrapper->GetImageBase();
  labelWrapper->SetImage4D(labelImage);

  // Point all layers at the (possibly new) reference space. This is needed for
  // an inactive segmentation too, since SetImage4D makes the reloaded layer its
  // own reference space.
  // TODO: all this reload logic should sit inside of GenericImageData
  m_Driver->GetCurrentImageData()->OnSegmentationReload();
  old_image = nullptr;

  if(m_Wrapper == m_Driver->GetCurrentImageData()->GetActiveSegmentationLayer())
    m_Driver->GetCurrentImageData()->SetCursorPositionRAS(cursor);

  m_Driver->InvokeEvent(LayerChangeEvent()); // important, to trigger renderer rebuild assemblies
}
