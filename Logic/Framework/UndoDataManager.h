/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: UndoDataManager.h,v $
  Language:  C++
  Date:      $Date: 2008/11/15 12:20:38 $
  Version:   $Revision: 1.4 $
  Copyright (c) 2007 Paul A. Yushkevich
  
  This file is part of ITK-SNAP 

  ITK-SNAP is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
 
  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.

  -----

  Copyright (c) 2003 Insight Software Consortium. All rights reserved.
  See ITKCopyright.txt or http://www.itk.org/HTML/Copyright.htm for details.

  This software is distributed WITHOUT ANY WARRANTY; without even
  the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
  PURPOSE.  See the above copyright notices for more information. 

=========================================================================*/
#ifndef __UndoDataManager_h_
#define __UndoDataManager_h_

#include <vector>
#include <list>

#include <RLEImage.h>
#include <itkObject.h>
#include "SNAPCommon.h"

/**
 * The Delta class represents a difference between two images used in
 * the Undo system. It only supports linear traversal of images and
 * stores differences in an RLE (run length encoding) format.
 */
template <typename TPixel>
class UndoDelta
{
public:
  typedef itk::ImageRegion<3> RegionType;

  UndoDelta();

  void SetRegion(const RegionType &region)
  { this->m_Region = region; }

  const RegionType &GetRegion()
  { return m_Region; }

  void Encode(const TPixel &value);

  /** Encode the same value for a run of voxels */
  void Encode(const TPixel &value, size_t count);

  void FinishEncoding();

  size_t GetNumberOfRLEs()
  { return m_Array.size(); }

  TPixel GetRLEValue(size_t i)
  { return m_Array[i].second; }

  size_t GetRLELength(size_t i)
  { return m_Array[i].first; }

  unsigned long GetUniqueID() const
  { return m_UniqueID; }

  UndoDelta & operator = (const UndoDelta &other);

protected:
  typedef std::pair<size_t, TPixel> RLEPair;
  typedef std::vector<RLEPair> RLEArray;
  RLEArray m_Array;
  size_t m_CurrentLength;
  TPixel m_LastValue;

  // The delta is associated with an image region
  RegionType m_Region;

  // Each delta is assigned a unique ID at creation
  unsigned long m_UniqueID;
  static unsigned long m_UniqueIDCounter;
};

/**
 * Some edits change more than the label image: for example, the AI brush also
 * keeps track of which of its objects each voxel belongs to, and which object
 * is selected. Such an edit attaches a payload to its commit, and the undo
 * system calls the payload after the commit's deltas have been undone or
 * redone, so that it can put back its own state.
 */
class UndoCommitPayload : public itk::Object
{
public:
  irisITKAbstractObjectMacro(UndoCommitPayload, itk::Object)

  /** Called after the commit's deltas have been undone */
  virtual void OnUndo() = 0;

  /** Called after the commit's deltas have been redone */
  virtual void OnRedo() = 0;

protected:
  UndoCommitPayload() {}
  virtual ~UndoCommitPayload() {}
};

/**
 * A "commit" to the undo system consists of one or more deltas. For example
 * in paintbrush drawing, as you drag the paintbrush, deltas are generated, but
 * these deltas are associated with a single commit. The commit owns the deltas
 * and deletes them when it is itself deleted.
 */
template<typename TPixel> class UndoDataManagerCommit
{
public:
  typedef UndoDelta<TPixel> Delta;
  typedef std::list<Delta *> DList;
  typedef typename DList::iterator DIterator;
  typedef typename DList::const_iterator DConstIterator;

  UndoDataManagerCommit(const DList &list, const char *name, UndoCommitPayload *payload = nullptr);
  void DeleteDeltas();
  size_t GetNumberOfRLEs() const;
  const DList &GetDeltas() const { return m_Deltas; }

  /** What the commit did, e.g., "Drawing with paintbrush" (not shown in the
      GUI yet, but it could be, e.g., in the undo menu item) */
  const std::string &GetName() const { return m_Name; }

  /** The payload of the commit, or nullptr */
  UndoCommitPayload *GetPayload() const { return m_Payload; }

protected:
  DList m_Deltas;
  std::string m_Name;

  // The commit keeps the payload alive. Commits are copied into the commit
  // list, and the copies share it
  SmartPtr<UndoCommitPayload> m_Payload;
};


/**
 * \class UndoDataManager
 * \brief Manages data (delta updates) for undo/redo in itk-snap
 */
template<typename TPixel> class UndoDataManager
{
public:

  typedef itk::ImageRegion<3> RegionType;



  /** List of deltas and related iterators */
  typedef UndoDelta<TPixel> Delta;
  typedef std::list<Delta *> DList;
  typedef typename DList::iterator DIterator;
  typedef typename DList::const_iterator DConstIterator;

  using Commit = UndoDataManagerCommit<TPixel>;

  UndoDataManager(size_t nMinCommits, size_t nMaxTotalSize);

  /** Add a delta to the staging list. The staging list must be committed */
  void AddDeltaToStaging(Delta *delta);

  /**
   * Commit the deltas in the staging list - returns total number of RLEs
   * updated. A commit with no RLEs is dropped, unless it has a payload
   */
  int CommitStaging(const char *text, UndoCommitPayload *payload = nullptr);

  /** Clear the undo stack (removes all commits) */
  void Clear();

  bool IsUndoPossible();
  const Commit &GetCommitForUndo();
  const Commit &PeekCommit(unsigned int commit) const;

  bool IsRedoPossible();
  const Commit &GetCommitForRedo();

  size_t GetNumberOfCommits() const
    { return m_CommitList.size(); }

private:

  // Current staging list - where deltas are added
  DList m_StagingList;

  // List of commits typedefs
  typedef std::list<Commit> CList;
  typedef typename CList::iterator CIterator;
  typedef typename CList::const_iterator CConstIterator;

  // A list of commits
  CList m_CommitList;
  CIterator m_Position;
  size_t m_TotalSize, m_MinCommits, m_MaxTotalSize;
};



#endif // __UndoDataManager_h_
