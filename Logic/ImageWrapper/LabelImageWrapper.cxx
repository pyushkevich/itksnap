/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: LabelImageWrapper.cxx,v $
  Language:  C++
  Date:      $Date: 2018/01/05 $
  Version:   $Revision: 1 $
  Copyright (c) 2018 Paul A. Yushkevich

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

  -----

  Copyright (c) 2003 Insight Software Consortium. All rights reserved.
  See ITKCopyright.txt or http://www.itk.org/HTML/Copyright.htm for details.

  This software is distributed WITHOUT ANY WARRANTY; without even
  the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
  PURPOSE.  See the above copyright notices for more information.

=========================================================================*/
#include "LabelImageWrapper.h"
#include "UndoDataManager.h"
#include "Rebroadcaster.h"

LabelImageWrapper::LabelImageWrapper()
{
}

LabelImageWrapper::~LabelImageWrapper()
{
  for(auto p : m_TimePointUndoManagers)
    delete p;
}

void LabelImageWrapper::UpdateWrappedImages(
    Image4DType *image_4d,
    ImageBaseType *refSpace,
    ITKTransformType *tran)
{
  Superclass::UpdateWrappedImages(image_4d, refSpace, tran);

  // Clean up existing undo managers
  for(auto p : m_TimePointUndoManagers)
    delete p;

  // Set up new undo managers
  m_TimePointUndoManagers.resize(this->GetNumberOfTimePoints());
  for(auto &p : m_TimePointUndoManagers)
    p = new UndoManagerType(4, 200000);

  // The object ids belonged to the old image
  m_TimePointObjectIds.clear();
  m_TimePointObjectIds.resize(this->GetNumberOfTimePoints());

  // Modified event on the image is rebroadcast as the WrapperImageChangeEvent
  Rebroadcaster::Rebroadcast(image_4d, itk::ModifiedEvent(), this, WrapperImageChangeEvent());

  // Modified event on each of the timepoints should also be rebroadcast
  for(auto &img : this->m_ImageTimePoints)
    Rebroadcaster::Rebroadcast(img, itk::ModifiedEvent(), this, WrapperImageChangeEvent());
}

void LabelImageWrapper::StoreIntermediateUndoDelta(UndoManagerDelta *delta)
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];
  um->AddDeltaToStaging(delta);
}

bool LabelImageWrapper::StoreUndoPoint(const char *text, UndoManagerDelta *delta,
                                       std::shared_ptr<UndoCommitPayload> payload)
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];

  // If there is a delta, add it to staging
  if(delta)
    um->AddDeltaToStaging(delta);

  // Commit the deltas. With a payload, the commit is made even if no voxels
  // changed
  return um->CommitStaging(text, payload) > 0 || payload;
}

void LabelImageWrapper::ClearUndoPoints()
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];
  um->Clear();
}

void LabelImageWrapper::ClearUndoPointsForAllTimePoints()
{
  for(auto um : m_TimePointUndoManagers)
    um->Clear();
}

bool LabelImageWrapper::IsUndoPossible()
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];
  return um->IsUndoPossible();
}

template <class TImage>
void LabelImageWrapper::ApplyDelta(TImage *image, UndoDelta<typename TImage::PixelType> *delta, bool forward)
{
  // Iterator for the relevant region of the image
  itk::ImageRegionIterator<TImage> it(image, delta->GetRegion());

  // Iterate over the rles in the delta
  for(size_t i = 0; i < delta->GetNumberOfRLEs(); i++)
    {
    size_t n = delta->GetRLELength(i);
    typename TImage::PixelType d = delta->GetRLEValue(i);
    for(size_t j = 0; j < n; j++)
      {
      if(d != 0)
        it.Set(forward ? it.Get() + d : it.Get() - d);
      ++it;
      }
    }
}

void LabelImageWrapper::Undo()
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];

  // Get the commit for the undo
  const UndoManagerType::Commit &commit = um->GetCommitForUndo();

  // Undo the deltas in reverse order
  UndoManagerType::DList::const_reverse_iterator dit = commit.GetDeltas().rbegin();
  for(; dit != commit.GetDeltas().rend(); ++dit)
    ApplyDelta(m_Image, *dit, false);

  // Set modified flags
  this->PixelsModified();

  // Let the payload put back its own state
  if(commit.GetPayload())
    commit.GetPayload()->OnUndo();
}

bool LabelImageWrapper::IsRedoPossible()
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];
  return um->IsRedoPossible();
}

void LabelImageWrapper::Redo()
{
  UndoManagerType *um = m_TimePointUndoManagers[m_TimePointIndex];

  // Get the commit for the redo
  const UndoManagerType::Commit &commit = um->GetCommitForRedo();

  // Redo the deltas in order
  UndoManagerType::DList::const_iterator dit = commit.GetDeltas().begin();
  for(; dit != commit.GetDeltas().end(); ++dit)
    ApplyDelta(m_Image, *dit, true);

  // Set modified flags
  this->PixelsModified();

  // Let the payload put back its own state
  if(commit.GetPayload())
    commit.GetPayload()->OnRedo();
}

LabelImageWrapper::ObjectIdImageType *LabelImageWrapper::GetObjectIdImage()
{
  if(m_TimePointIndex >= m_TimePointObjectIds.size())
    return nullptr;
  return m_TimePointObjectIds[m_TimePointIndex];
}

LabelImageWrapper::ObjectIdImageType *LabelImageWrapper::GetOrCreateObjectIdImage()
{
  if(m_TimePointObjectIds.size() < this->GetNumberOfTimePoints())
    m_TimePointObjectIds.resize(this->GetNumberOfTimePoints());

  SmartPtr<ObjectIdImageType> &ids = m_TimePointObjectIds[m_TimePointIndex];
  if(!ids)
    {
    // Same geometry as the label image, all zero
    ids = ObjectIdImageType::New();
    ids->CopyInformation(m_Image);
    ids->SetRegions(m_Image->GetBufferedRegion());
    ids->Allocate();
    ids->FillBuffer(0);
    }
  return ids;
}

bool LabelImageWrapper::HasObjectIds() const
{
  for(const auto &ids : m_TimePointObjectIds)
    if(ids)
      return true;
  return false;
}

void LabelImageWrapper::DropObjectIds()
{
  for(auto &ids : m_TimePointObjectIds)
    ids = nullptr;
}

void LabelImageWrapper::ApplyObjectIdDelta(unsigned int time_point, ObjectIdDelta *delta, bool forward)
{
  // There must be object ids at that time point, or the delta has nothing to
  // apply to
  assert(time_point < m_TimePointObjectIds.size() && m_TimePointObjectIds[time_point]);
  ApplyDelta(m_TimePointObjectIds[time_point].GetPointer(), delta, forward);
  m_TimePointObjectIds[time_point]->Modified();
}

const
LabelImageWrapper::UndoManagerType *
LabelImageWrapper
::GetUndoManager() const
{
  return m_TimePointUndoManagers[m_TimePointIndex];
}

LabelImageWrapper::UndoManagerDelta *
LabelImageWrapper::CompressImage() const
{
  UndoManagerDelta *new_cumulative = new UndoManagerDelta();

  itk::ImageRegionConstIterator<ImageType> it(m_Image, m_Image->GetLargestPossibleRegion());
  for (; !it.IsAtEnd(); ++it)
    new_cumulative->Encode(it.Get());

  new_cumulative->FinishEncoding();
  return new_cumulative;
}

LabelImageWrapper::GenerateImageForUndoRedoResult
LabelImageWrapper::GenerateImageForRedo(const UndoDataManagerCommitType &commit,
                                        ImageType                   *img_delta,
                                        LabelType                    activeLabel)
{
  GenerateImageForUndoRedoResult result = {0u, 0u, 0u};
  for (auto *delta : commit.GetDeltas())
  {
    // Iterator for the relevant region in the label image
    using IteratorType = itk::ImageRegionIterator<LabelImageWrapper::ImageType>;
    using CIteratorType = itk::ImageRegionConstIterator<LabelImageWrapper::ImageType>;
    CIteratorType src_it(this->GetImage(), delta->GetRegion());
    IteratorType  dst_it(img_delta, delta->GetRegion());

    // Iterate over the rles in the delta
    for (size_t i = 0; i < delta->GetNumberOfRLEs(); i++)
    {
      size_t    n = delta->GetRLELength(i);
      LabelType d = delta->GetRLEValue(i);
      for (size_t j = 0; j < n; j++)
      {
        if (d != 0)
        {
          LabelType old_value = src_it.Get();
          LabelType new_value = old_value + d;
          if (new_value == activeLabel)
          {
            dst_it.Set(1);
            result.n_foreground++;
          }
          else if (new_value == 0)
          {
            dst_it.Set(1);
            result.n_background++;
          }
          else
          {
            result.n_other++;
          }
        }
        ++src_it;
        ++dst_it;
      }
    }
  }

  return result;
}
