#ifndef RLEROWPIECES_H
#define RLEROWPIECES_H

#include "RLEImage.h"
#include <algorithm>
#include <vector>

/**
  Helpers for working with 3D run-length encoded images (RLEImage) a row at a
  time, rather than a voxel at a time. Each row of an RLEImage is a list of
  runs along x, so most of what we want to know about a row (e.g., where it
  has some label) can be read straight from its runs. A large label, like a
  liver, has millions of voxels but only thousands of runs, so this is much
  faster than looking at the voxels one by one.

  A row is described by the pieces where something holds. A piece is a range
  of x, from x0 up to (but not including) x1. The pieces of a row are sorted
  along x, and they neither overlap nor touch.
  */
namespace RLERowPieces
{

struct Piece
{
  itk::IndexValueType x0, x1;
};

typedef std::vector<Piece> Pieces;

/**
  The pieces of row (y, z) of an image where the voxels pass a test, which is
  given a voxel value and returns a bool. Runs next to each other that both
  pass make one piece (a row can have two runs with the same value next to
  each other)
  */
template <class TImage, class F>
Pieces Find(const TImage *image, itk::IndexValueType y, itk::IndexValueType z, F test)
{
  Pieces out;
  itk::IndexValueType x = image->GetBufferedRegion().GetIndex(0);
  for(const auto &run : image->GetBuffer()->GetPixel({{ y, z }}))
    {
    if(test(run.second))
      {
      if(!out.empty() && out.back().x1 == x)
        out.back().x1 += run.first;
      else
        out.push_back({ x, x + (itk::IndexValueType) run.first });
      }
    x += run.first;
    }
  return out;
}

/** The parts of a row that are in both lists of pieces */
inline Pieces Intersect(const Pieces &a, const Pieces &b)
{
  Pieces out;
  for(size_t i = 0, j = 0; i < a.size() && j < b.size(); )
    {
    itk::IndexValueType x0 = std::max(a[i].x0, b[j].x0), x1 = std::min(a[i].x1, b[j].x1);
    if(x0 < x1)
      out.push_back({ x0, x1 });
    if(a[i].x1 < b[j].x1)
      i++;
    else
      j++;
    }
  return out;
}

/**
  The same pieces as Find, one at a time, without making a list of them. This
  is for code that only needs to go through the pieces once, e.g., together
  with the pieces of another row (see ForEachIntersection). The row must not
  change while the iterator is used
  */
template <class TImage, class F>
class PieceIterator
{
public:
  typedef typename TImage::RLLine RLLine;

  PieceIterator(const TImage *image, itk::IndexValueType y, itk::IndexValueType z, F test)
    : m_Line(image->GetBuffer()->GetPixel({{ y, z }})), m_Test(test),
      m_X(image->GetBufferedRegion().GetIndex(0))
  {
    this->Next();
  }

  bool IsAtEnd() const { return m_AtEnd; }
  const Piece &Get() const { return m_Piece; }
  PieceIterator &operator++() { this->Next(); return *this; }

private:
  // Skip the runs that fail the test, then take the runs that pass it
  void Next()
  {
    size_t n = m_Line.size();
    while(m_Run < n && !m_Test(m_Line[m_Run].second))
      m_X += m_Line[m_Run++].first;
    if(m_Run == n)
      {
      m_AtEnd = true;
      return;
      }
    m_Piece.x0 = m_X;
    while(m_Run < n && m_Test(m_Line[m_Run].second))
      m_X += m_Line[m_Run++].first;
    m_Piece.x1 = m_X;
  }

  const RLLine &m_Line;
  F m_Test;
  itk::IndexValueType m_X;
  size_t m_Run = 0;
  Piece m_Piece = { 0, 0 };
  bool m_AtEnd = false;
};

/** An iterator over the pieces of row (y, z) where a test holds */
template <class TImage, class F>
PieceIterator<TImage, F> Iterate(const TImage *image, itk::IndexValueType y, itk::IndexValueType z, F test)
{
  return PieceIterator<TImage, F>(image, y, z, test);
}

/**
  Call f(x0, x1) for each part of a row that is in the pieces of both
  iterators, in order along x, without making lists of pieces
  */
template <class IA, class IB, class F>
void ForEachIntersection(IA a, IB b, F f)
{
  while(!a.IsAtEnd() && !b.IsAtEnd())
    {
    itk::IndexValueType x0 = std::max(a.Get().x0, b.Get().x0), x1 = std::min(a.Get().x1, b.Get().x1);
    if(x0 < x1)
      f(x0, x1);
    if(a.Get().x1 < b.Get().x1)
      ++a;
    else
      ++b;
    }
}

/** The parts of the pieces from x0 up to (but not including) x1 */
inline Pieces Clip(const Pieces &a, itk::IndexValueType x0, itk::IndexValueType x1)
{
  Pieces out;
  for(const Piece &p : a)
    {
    itk::IndexValueType lo = std::max(p.x0, x0), hi = std::min(p.x1, x1);
    if(lo < hi)
      out.push_back({ lo, hi });
    }
  return out;
}

} // namespace RLERowPieces

#endif // RLEROWPIECES_H
