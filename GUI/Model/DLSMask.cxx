#include "DLSMask.h"
#include <algorithm>
#include <cassert>
#include <tuple>

DLSMask::RegionType DLSMask::Union(const RegionType &a, const RegionType &b)
{
  if(a.GetNumberOfPixels() == 0)
    return b;
  if(b.GetNumberOfPixels() == 0)
    return a;
  itk::Index<3> lo;
  itk::Size<3> sz;
  for(unsigned int d = 0; d < 3; d++)
    {
    lo[d] = std::min(a.GetIndex(d), b.GetIndex(d));
    auto hi = std::max(a.GetUpperIndex()[d], b.GetUpperIndex()[d]);
    sz[d] = hi - lo[d] + 1;
    }
  return RegionType(lo, sz);
}

size_t DLSMask::Offset(const RegionType &region, const itk::Index<3> &index)
{
  auto o = region.GetIndex();
  auto s = region.GetSize();
  return (index[0] - o[0]) + s[0] * ((index[1] - o[1]) + s[1] * (index[2] - o[2]));
}

void DLSMask::AppendRun(const itk::Index<3> &start, size_t length)
{
  // The runs are made into the run-length image once, from runs in order
  assert(!m_RLE);
  if(length == 0)
    return;

  // A run that continues the last one makes it longer, so that each row is
  // stored the same way however its voxels were added
  Run *last = m_Pending.empty() ? nullptr : &m_Pending.back();
  if(last && last->start[1] == start[1] && last->start[2] == start[2] &&
     last->start[0] + (itk::IndexValueType) last->length == start[0])
    last->length += length;
  else
    {
    assert(!last || Offset(m_ImageRegion, start) > Offset(m_ImageRegion, last->start) + last->length - 1);
    m_Pending.push_back({ start, length });
    }

  RegionType run(start, {{ (itk::SizeValueType) length, 1, 1 }});
  m_BoundingBox = m_Count == 0 ? run : Union(m_BoundingBox, run);
  m_Count += length;
}

void DLSMask::AppendOffsets(size_t offset, size_t length)
{
  // Split the voxels into runs along the rows of the image region
  const auto &r = m_ImageRegion;
  size_t nx = r.GetSize(0), ny = r.GetSize(1);
  while(length > 0)
    {
    size_t x = offset % nx, row = offset / nx;
    size_t n = std::min(length, nx - x);
    itk::Index<3> start = {{ r.GetIndex(0) + (itk::IndexValueType) x,
                             r.GetIndex(1) + (itk::IndexValueType) (row % ny),
                             r.GetIndex(2) + (itk::IndexValueType) (row / ny) }};
    this->AppendRun(start, n);
    offset += n;
    length -= n;
    }
}

void DLSMask::Finish() const
{
  if(m_RLE || m_Count == 0)
    return;

  // The image covers the bounding box: each of its rows is a run-length line
  // as long as the box is wide
  m_RLE = RLEMaskImage::New();
  m_RLE->SetRegions(m_BoundingBox);
  m_RLE->Allocate();
  auto *lines = m_RLE->GetBuffer().GetPointer();

  typedef RLEMaskImage::RLLine RLLine;
  const auto &bb = m_BoundingBox;
  itk::IndexValueType x0 = bb.GetIndex(0), x_end = x0 + (itk::IndexValueType) bb.GetSize(0);
  size_t p = 0, n = m_Pending.size();
  for(itk::IndexValueType z = bb.GetIndex(2); z <= bb.GetUpperIndex()[2]; z++)
    for(itk::IndexValueType y = bb.GetIndex(1); y <= bb.GetUpperIndex()[1]; y++)
      {
      RLLine line;
      itk::IndexValueType x = x0;
      for(; p < n && m_Pending[p].start[1] == y && m_Pending[p].start[2] == z; p++)
        {
        // A run of voxels in the set, after a run of voxels not in it
        const Run &run = m_Pending[p];
        if(run.start[0] > x)
          line.emplace_back(run.start[0] - x, 0);
        line.emplace_back(run.length, 1);
        x = run.start[0] + (itk::IndexValueType) run.length;
        }
      if(x < x_end)
        line.emplace_back(x_end - x, 0);
      lines->SetPixel({{ y, z }}, line);
      }

  m_Pending.clear();
  m_Pending.shrink_to_fit();
}

DLSMask DLSMask::FromImage(const MaskImage *image)
{
  DLSMask mask(image->GetBufferedRegion());
  const unsigned char *p = image->GetBufferPointer();
  size_t n = image->GetBufferedRegion().GetNumberOfPixels();
  for(size_t i = 0; i < n; )
    {
    if(!p[i])
      {
      i++;
      continue;
      }
    size_t j = i;
    while(j < n && p[j])
      j++;
    mask.AppendOffsets(i, j - i);
    i = j;
    }
  return mask;
}

DLSMask DLSMask::FromVoxels(const RegionType &image_region, std::vector<itk::Index<3>> voxels)
{
  // Sort the voxels in the order of the image region (x fastest) and drop the
  // ones that come more than once. Voxels next to each other along x make one
  // run (see AppendRun)
  auto before = [](const itk::Index<3> &a, const itk::Index<3> &b) {
    return std::make_tuple(a[2], a[1], a[0]) < std::make_tuple(b[2], b[1], b[0]);
  };
  std::sort(voxels.begin(), voxels.end(), before);
  voxels.erase(std::unique(voxels.begin(), voxels.end()), voxels.end());
  DLSMask mask(image_region);
  for(const auto &v : voxels)
    mask.Append(v);
  return mask;
}

const DLSMask::RLEMaskImage *DLSMask::GetRLEImage() const
{
  this->Finish();
  return m_RLE;
}

const DLSMask::RLEMaskImage::RLLine *DLSMask::GetRow(itk::IndexValueType y, itk::IndexValueType z) const
{
  const auto &bb = m_BoundingBox;
  if(m_Count == 0 || y < bb.GetIndex(1) || y > bb.GetUpperIndex()[1] || z < bb.GetIndex(2) ||
     z > bb.GetUpperIndex()[2])
    return nullptr;
  this->Finish();
  return &m_RLE->GetBuffer()->GetPixel({{ y, z }});
}

bool DLSMask::Contains(const itk::Index<3> &index) const
{
  if(m_Count == 0 || !m_BoundingBox.IsInside(index))
    return false;

  this->Finish();
  return m_RLE->GetPixel(index) != 0;
}

RLERowPieces::Pieces DLSMask::GetRowPieces(itk::IndexValueType y, itk::IndexValueType z) const
{
  const auto *row = this->GetRow(y, z);
  if(!row)
    return RLERowPieces::Pieces();
  return RLERowPieces::FindInLine(*row, m_BoundingBox.GetIndex(0), [](unsigned char v) { return v != 0; });
}

DLSMask::RowCursor DLSMask::GetRowCursor(itk::IndexValueType y, itk::IndexValueType z) const
{
  // With no row, the cursor reads 0 everywhere
  return RowCursor(this->GetRow(y, z), m_BoundingBox.GetIndex(0), m_BoundingBox.GetUpperIndex()[0] + 1);
}

void DLSMask::FillRow(itk::IndexValueType y, itk::IndexValueType z,
                      itk::IndexValueType x0, size_t width, unsigned char *out) const
{
  std::fill(out, out + width, 0);
  if(width == 0)
    return;
  this->ForEachRun(RegionType({{ x0, y, z }}, {{ (itk::SizeValueType) width, 1, 1 }}),
                   [&](const itk::Index<3> &start, size_t length) {
                     std::fill(out + (start[0] - x0), out + (start[0] - x0) + length, 1);
                   });
}

void DLSMask::ForEachRun(const RunCallback &f) const
{
  this->ForEachRun(m_BoundingBox, f);
}

void DLSMask::ForEachRun(const RegionType &region, const RunCallback &f) const
{
  // Only the rows of the region that the bounding box has can have voxels
  RegionType r = region;
  if(m_Count == 0 || !r.Crop(m_BoundingBox))
    return;
  this->Finish();

  // Each row of the run-length image starts at the left of the bounding box,
  // and the runs are cut to the region along x
  auto *lines = m_RLE->GetBuffer().GetPointer();
  itk::IndexValueType x_lo = r.GetIndex(0), x_hi = r.GetUpperIndex()[0] + 1;
  for(itk::IndexValueType z = r.GetIndex(2); z <= r.GetUpperIndex()[2]; z++)
    for(itk::IndexValueType y = r.GetIndex(1); y <= r.GetUpperIndex()[1]; y++)
      {
      itk::IndexValueType x = m_BoundingBox.GetIndex(0);
      for(const auto &seg : lines->GetPixel({{ y, z }}))
        {
        itk::IndexValueType a = std::max(x, x_lo), b = std::min(x + (itk::IndexValueType) seg.first, x_hi);
        if(seg.second && a < b)
          f(itk::Index<3>({{ a, y, z }}), (size_t) (b - a));
        x += seg.first;
        if(x >= x_hi)
          break;
        }
      }
}

itk::Index<3> DLSMask::GetFirstVoxel() const
{
  assert(m_Count > 0);
  bool found = false;
  itk::Index<3> first = m_BoundingBox.GetIndex();
  this->ForEachRun([&](const itk::Index<3> &start, size_t) {
    if(!found)
      first = start;
    found = true;
  });
  return first;
}

SmartPtr<DLSMask::MaskImage> DLSMask::ToImage(const itk::ImageBase<3> *reference) const
{
  SmartPtr<MaskImage> image = MaskImage::New();
  image->CopyInformation(reference);
  image->SetRegions(m_ImageRegion);
  image->Allocate();
  image->FillBuffer(0);
  unsigned char *p = image->GetBufferPointer();
  this->ForEachRun([&](const itk::Index<3> &start, size_t length) {
    size_t offset = Offset(m_ImageRegion, start);
    std::fill(p + offset, p + offset + length, 1);
  });
  return image;
}

bool DLSMask::operator==(const DLSMask &other) const
{
  if(m_Count != other.m_Count || m_BoundingBox != other.m_BoundingBox)
    return false;
  if(m_Count == 0)
    return true;

  this->Finish();
  other.Finish();
  typedef DLSMask::RLEMaskImage::BufferType LineImage;
  itk::ImageRegionConstIterator<LineImage> a(m_RLE->GetBuffer(), m_RLE->GetBuffer()->GetBufferedRegion());
  itk::ImageRegionConstIterator<LineImage> b(other.m_RLE->GetBuffer(), other.m_RLE->GetBuffer()->GetBufferedRegion());
  for(; !a.IsAtEnd(); ++a, ++b)
    if(a.Get() != b.Get())
      return false;
  return true;
}
