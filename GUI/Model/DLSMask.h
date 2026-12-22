#ifndef DLSMASK_H
#define DLSMASK_H

#include "SNAPCommon.h"
#include "RLEImage.h"
#include "RLERowPieces.h"
#include <itkImage.h>
#include <functional>
#include <vector>

/**
  A set of voxels of the segmentation image, stored compactly. The AI brush
  uses it for all the sets of voxels it works with, for example:
  - drawn interactions: the voxels a scribble or a lasso went over, which
    are sent to the server, and kept in the object's history so that they can
    be sent again when the server's state is restored;
  - the server's results;
  - the object's voxels after each step, and its starting voxels (see
    DLSObject).

  The mask is described by two regions, both in the index space of the segmentation
  image (the same indices as the label image's voxels):
  - The image region is the region of the whole segmentation image the set
    belongs to (its buffered region). Offsets (see Offset()) count voxels in
    this region, x fastest, and a mask made into an image with ToImage() has
    this region.
  - The bounding box is the smallest region inside the image region that has
    all the voxels of the set; it is empty for an empty set. Only this region
    is stored.

  The voxels are stored as a run-length encoded image (RLEImage, like the
  labels) whose region is the bounding box: each row of the box is a list of
  runs. Lesions and strokes are small compared to the image, so a mask takes
  little space, and even a large mask takes much less than the image. Masks
  are never made into full images except for the tests: they are read a row
  at a time, as the pieces of the row that are in the set (GetRowPieces, like
  the rows of the labels, see RLERowPieces), or a run at a time (ForEachRun).
  They are also sent to the server as runs within the bounding box (see
  DeepLearningSegmentationModel.cxx).

  Voxels are added in the order of the image region (x fastest), a run at a
  time (or a voxel at a time); the run-length image is made when the set is
  first used, and the set does not change after that. Voxels that come in any
  order, e.g., the voxels a brush stroke went over, can be made into a mask
  with FromVoxels().

  Voxels are given by their index in the segmentation image. Offsets (see
  Offset()) are only used for data that comes as a flat array of voxels, like
  a mask image (FromImage, AppendOffsets).
  */
class DLSMask
{
public:
  // A region of the segmentation, a mask as a full image (only the tests
  // use these), and the run-length image the voxels are stored in
  typedef itk::ImageRegion<3> RegionType;
  typedef itk::Image<unsigned char, 3> MaskImage;
  typedef RLEImage<unsigned char> RLEMaskImage;

  /** Called with each run of voxels: its first voxel, and the number of
      voxels along x */
  typedef std::function<void(const itk::Index<3> &start, size_t length)> RunCallback;

  /** An empty mask. Voxels can only be added to a mask that was given its
      image region */
  DLSMask() {}
  explicit DLSMask(const RegionType &image_region) : m_ImageRegion(image_region) {}

  /** Add a voxel; voxels must be added in increasing order */
  void Append(const itk::Index<3> &index) { this->AppendRun(index, 1); }

  /** Add a run of voxels along x, which must stay in one row of the image
      region; runs must be added in increasing order */
  void AppendRun(const itk::Index<3> &start, size_t length);

  /** Add the voxels at offsets offset ... offset + length - 1, which may
      span rows; runs must be added in increasing order. This is for data that
      comes as a flat array of voxels */
  void AppendOffsets(size_t offset, size_t length);

  /** The voxels of a mask image that are not 0 */
  static DLSMask FromImage(const MaskImage *image);

  /** Some voxels of the image region, in any order and maybe more than once
      (e.g., the voxels a brush stroke went over) */
  static DLSMask FromVoxels(const RegionType &image_region, std::vector<itk::Index<3>> voxels);

  /** The voxels of a run-length image (e.g., labels) that are not 0 */
  template <class TPixel>
  static DLSMask FromRLE(const RLEImage<TPixel> *image);

  /** Whether there are no voxels, how many there are, and whether a voxel
      is one of them */
  bool IsEmpty() const { return m_Count == 0; }
  size_t GetCount() const { return m_Count; }
  bool Contains(const itk::Index<3> &index) const;

  /**
    The bounding box: the smallest region with all the voxels, in the index
    space of the segmentation image (empty for an empty mask)
    */
  const RegionType &GetBoundingBox() const { return m_BoundingBox; }

  /** The image region: the region of the whole segmentation image the
      voxels belong to, which offsets count in */
  const RegionType &GetImageRegion() const { return m_ImageRegion; }

  /** The stored run-length image, whose region is the bounding box
      (nullptr if empty) */
  const RLEMaskImage *GetRLEImage() const;

  /** The pieces of row (y, z) that are in the set, in order along x (see
      RLERowPieces). There are none if the row has no voxels */
  RLERowPieces::Pieces GetRowPieces(itk::IndexValueType y, itk::IndexValueType z) const;

  /** A cursor on row (y, z), for reading it side by side with the rows of
      other images, a stretch at a time (see RLERowPieces::RunCursor). Its
      value is 1 for the voxels in the set and 0 for the others. The mask must
      outlive the cursor */
  typedef RLERowPieces::RunCursor<RLEMaskImage::RLLine> RowCursor;
  RowCursor GetRowCursor(itk::IndexValueType y, itk::IndexValueType z) const;

  /**
    Fill out[0 .. width-1] with 1 for the voxels (x0 + i, y, z) in the set and
    0 for the others
    */
  void FillRow(itk::IndexValueType y, itk::IndexValueType z,
               itk::IndexValueType x0, size_t width, unsigned char *out) const;

  /** Call f(start, length) for each run of voxels, in order */
  void ForEachRun(const RunCallback &f) const;

  /** The same for the voxels in a region only (e.g., one slice), with the
      runs cut to the region */
  void ForEachRun(const RegionType &region, const RunCallback &f) const;

  /** The first voxel, in the order of the image region (the mask must not
      be empty) */
  itk::Index<3> GetFirstVoxel() const;

  /** A full-size mask image of the voxels, with the geometry of a reference
      image; for the tests */
  SmartPtr<MaskImage> ToImage(const itk::ImageBase<3> *reference) const;

  /** Masks are equal if they have the same voxels (the image regions are
      not compared) */
  bool operator==(const DLSMask &other) const;
  bool operator!=(const DLSMask &other) const { return !(*this == other); }

  /** The offset of a voxel in an image region: the number of voxels before
      it in the region, x fastest */
  static size_t Offset(const RegionType &region, const itk::Index<3> &index);

  /** The smallest region with both regions (an empty region adds nothing) */
  static RegionType Union(const RegionType &a, const RegionType &b);

private:
  // Make the run-length image from the runs added so far
  void Finish() const;

  // The runs of row (y, z), which cover the bounding box along x, or nullptr
  // if the row is outside the bounding box (it has no voxels)
  const RLEMaskImage::RLLine *GetRow(itk::IndexValueType y, itk::IndexValueType z) const;

  // The image region, the bounding box, and the number of voxels
  RegionType m_ImageRegion, m_BoundingBox;
  size_t m_Count = 0;

  // The runs added and not yet made into the run-length image, and that
  // image. Masks are copied around, and share the run-length image, which
  // doesn't change once it is made
  struct Run
  {
    itk::Index<3> start;
    size_t length;
  };
  mutable std::vector<Run> m_Pending;
  mutable SmartPtr<RLEMaskImage> m_RLE;
};

template <class TPixel>
DLSMask DLSMask::FromRLE(const RLEImage<TPixel> *image)
{
  // The voxels are read from the runs of each row of the image
  RegionType region = image->GetBufferedRegion();
  DLSMask mask(region);
  auto nonzero = [](TPixel v) { return v != 0; };
  for(itk::IndexValueType z = region.GetIndex(2); z <= region.GetUpperIndex()[2]; z++)
    for(itk::IndexValueType y = region.GetIndex(1); y <= region.GetUpperIndex()[1]; y++)
      for(const auto &p : RLERowPieces::Find(image, y, z, nonzero))
        mask.AppendRun({{ p.x0, y, z }}, p.x1 - p.x0);
  return mask;
}

#endif // DLSMASK_H
