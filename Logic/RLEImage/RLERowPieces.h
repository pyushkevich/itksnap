#ifndef RLEROWPIECES_H
#define RLEROWPIECES_H

#include "RLEImage.h"
#include <algorithm>
#include <limits>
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

  For changing rows, RunCursor reads several rows side by side a stretch at a
  time, and LineBuilder makes the new row, which is then put back whole.
  */
namespace RLERowPieces
{

/** A piece of a row, from x0 up to (but not including) x1 */
struct Piece
{
  itk::IndexValueType x0, x1;
};

/** The pieces of a row, sorted along x */
typedef std::vector<Piece> Pieces;

/**
  The pieces of row (y, z) of an image where the voxels pass a test, which is
  given a voxel value and returns a bool. Runs next to each other that both
  pass make one piece (a row can have two runs with the same value next to
  each other)
  */
template <class TImage, class F>
Pieces Find(const TImage *image, itk::IndexValueType y, itk::IndexValueType z, F test);

/** The same for a run-length row (an RLLine) that starts at x */
template <class TLine, class F>
Pieces FindInLine(const TLine &line, itk::IndexValueType x, F test)
{
  Pieces out;
  for(const auto &run : line)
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

template <class TImage, class F>
Pieces Find(const TImage *image, itk::IndexValueType y, itk::IndexValueType z, F test)
{
  return FindInLine(image->GetBuffer()->GetPixel({{ y, z }}), image->GetBufferedRegion().GetIndex(0), test);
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

/** The parts of a row that are in the first list of pieces but not in the second */
inline Pieces Subtract(const Pieces &a, const Pieces &b)
{
  Pieces out;
  size_t j = 0;
  for(const Piece &p : a)
    {
    itk::IndexValueType x = p.x0;
    while(j < b.size() && b[j].x1 <= x)
      j++;
    for(size_t k = j; k < b.size() && b[k].x0 < p.x1; k++)
      {
      if(b[k].x0 > x)
        out.push_back({ x, b[k].x0 });
      x = std::max(x, b[k].x1);
      }
    if(x < p.x1)
      out.push_back({ x, p.x1 });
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

  /** Whether there are no more pieces, the current piece, and on to the
      next one */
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

  // The row and the test, the next run to look at and the x where it
  // starts, and the current piece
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

/**
  Reads a run-length row (an RLLine) from left to right, for code that goes
  through several rows together, a stretch at a time. The row covers x0 up to
  (but not including) x1, and outside of that, or if there is no row at all,
  the value is 0. Seek() moves forward to an x, and then Value() is the value
  there and RunEnd() is where that value ends
  */
template <class TLine>
class RunCursor
{
public:
  typedef typename TLine::value_type::second_type ValueType;

  RunCursor(const TLine *line, itk::IndexValueType x0, itk::IndexValueType x1)
    : m_Line(line), m_X0(x0), m_X1(x1), m_RunStart(x0), m_X(x0) {}

  /** Move forward to x (the cursor can't go back) */
  void Seek(itk::IndexValueType x)
  {
    m_X = x;
    if(m_Line && x >= m_X0)
      while(m_Run < m_Line->size() && m_RunStart + (itk::IndexValueType) (*m_Line)[m_Run].first <= x)
        m_RunStart += (*m_Line)[m_Run++].first;
  }

  /** The value at the x we are at, which is 0 outside of the row */
  ValueType Value() const
  {
    if(!m_Line || m_X < m_X0 || m_X >= m_X1 || m_Run >= m_Line->size())
      return ValueType(0);
    return (*m_Line)[m_Run].second;
  }

  /** Where the value we are at ends, i.e., the x of the next value. Past
      the end of the row, this is the largest x there is */
  itk::IndexValueType RunEnd() const
  {
    if(!m_Line || m_X >= m_X1 || m_Run >= m_Line->size())
      return std::numeric_limits<itk::IndexValueType>::max();
    if(m_X < m_X0)
      return m_X0;
    return m_RunStart + (itk::IndexValueType) (*m_Line)[m_Run].first;
  }

private:
  // The row and its range, the run we are in and where it starts, and the
  // x we are at
  const TLine *m_Line;
  itk::IndexValueType m_X0, m_X1, m_RunStart, m_X;
  size_t m_Run = 0;
};

/**
  Builds a run-length row (an RLLine) a run at a time, from left to right.
  Runs next to each other with the same value are joined, so that the row is
  stored the way RLEImage keeps its rows
  */
template <class TLine>
class LineBuilder
{
public:
  typedef typename TLine::value_type::first_type CounterType;
  typedef typename TLine::value_type::second_type ValueType;

  /** Append a run of a value. A run with no length is left out */
  void Append(ValueType value, itk::IndexValueType length)
  {
    if(length <= 0)
      return;
    if(!m_Line.empty() && m_Line.back().second == value)
      m_Line.back().first += (CounterType) length;
    else
      m_Line.push_back(std::make_pair((CounterType) length, value));
  }

  /** Append the part of a row from x0 up to x1, where the row starts at x */
  void AppendFrom(const TLine &line, itk::IndexValueType x, itk::IndexValueType x0, itk::IndexValueType x1)
  {
    for(const auto &run : line)
      {
      itk::IndexValueType a = std::max(x, x0), b = std::min(x + (itk::IndexValueType) run.first, x1);
      if(a < b)
        this->Append(run.second, b - a);
      x += run.first;
      if(x >= x1)
        break;
      }
  }

  /** The row built so far */
  TLine &GetLine() { return m_Line; }

private:
  // The row being built
  TLine m_Line;
};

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
