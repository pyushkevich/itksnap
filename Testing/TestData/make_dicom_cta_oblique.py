"""
Write the synthetic oblique 4D CTA series in dicom_cta_oblique/ used by the
DicomSeriesDetection test (#336): 5 slice positions x 3 time frames, with the
slice plane tilted by 20 degrees about the x axis. The 4D CTA reader used to
fix the slice order only for a plain axial series, so this one loaded mirrored.

  intensity = 100 * frame + slice, slice k at 2 * k mm along the slice normal

Usage: python make_dicom_cta_oblique.py dicom_cta_oblique
"""
import os, sys, numpy as np
from pydicom.dataset import Dataset, FileMetaDataset
from pydicom.uid import ExplicitVRLittleEndian, generate_uid, CTImageStorage

out = sys.argv[1]
os.makedirs(out, exist_ok=True)

# Fixed UIDs, so that the files only change when this script does
def uid(*key):
    return generate_uid(entropy_srcs=["itksnap-dicom-cta-oblique"] + [str(k) for k in key])

a = np.radians(20)
row, col = np.array([1.0, 0.0, 0.0]), np.array([0.0, np.cos(a), np.sin(a)])
normal = np.cross(row, col)

n_pos, n_frames, size, inst = 5, 3, 16, 0
for f in range(n_frames):
    for z in range(n_pos):
        inst += 1
        meta = FileMetaDataset()
        meta.MediaStorageSOPClassUID = CTImageStorage
        meta.MediaStorageSOPInstanceUID = uid(inst)
        meta.TransferSyntaxUID = ExplicitVRLittleEndian
        ds = Dataset(); ds.file_meta = meta
        ds.SOPClassUID = CTImageStorage
        ds.SOPInstanceUID = meta.MediaStorageSOPInstanceUID
        ds.Modality = "CT"; ds.Manufacturer = "GE MEDICAL SYSTEMS"
        ds.PatientName = "Synthetic^Test"; ds.PatientID = "0"
        ds.StudyInstanceUID = uid("study"); ds.SeriesInstanceUID = uid("series")
        ds.SeriesNumber = 5; ds.SeriesDescription = "Oblique CTA"
        ds.InstanceNumber = inst
        pos = 2.0 * z * normal
        ds.ImagePositionPatient = [round(float(p), 6) for p in pos]
        ds.ImageOrientationPatient = [round(float(v), 6) for v in np.concatenate([row, col])]
        ds.SliceLocation = round(float(2.0 * z), 6)
        ds.SliceThickness = "2.0"
        ds.PixelSpacing = [1.0, 1.0]
        ds.Rows = size; ds.Columns = size
        ds.SamplesPerPixel = 1; ds.PhotometricInterpretation = "MONOCHROME2"
        ds.BitsAllocated = 16; ds.BitsStored = 16; ds.HighBit = 15
        ds.PixelRepresentation = 1
        ds.RescaleIntercept = 0; ds.RescaleSlope = 1
        ds.PixelData = np.full((size, size), 100 * f + z, dtype=np.int16).tobytes()
        ds.save_as(os.path.join(out, f"c_{inst:04d}.dcm"), enforce_file_format=True)
