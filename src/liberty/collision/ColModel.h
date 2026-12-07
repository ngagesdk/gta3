#pragma once

#include "templates.h"
#include "ColBox.h"
#include "ColSphere.h"
#include "ColLine.h"
#include "ColPoint.h"
#include "ColTriangle.h"

struct CColModel
{
	CColSphere boundingSphere;
	CColBox boundingBox;
	int16 numSpheres;
	int16 numLines;
	int16 numBoxes;
	int16 numTriangles;
	int32 level;
	bool ownsCollisionVolumes;	// missing on PS2
	CColSphere *spheres;
	CColLine *lines;
	CColBox *boxes;
	CompressedVector *vertices;
	CColTriangle *triangles;
	CColTrianglePlane *trianglePlanes;
#ifdef GTA_NGAGE
	// collision streaming (Collision.cpp, docs/NGAGE_MEMORY.md): vertices and
	// triangles of a model read from a .col file stay on the card and are read
	// back with its triangle planes, in the same LRU cache
	int32 ngFileOffset;	// file offset of the vertex count; -1: resident (not streamed)
	uint16 ngNumVertices;
	uint8 ngFile;		// CCollision collision file table index
	bool IsStreamed(void) const { return ngFileOffset >= 0; }
#endif

	CColModel(void);
	~CColModel(void);
	void RemoveCollisionVolumes(void);
	bool CalculateTrianglePlanes(void);
	void RemoveTrianglePlanes(void);
	CLink<CColModel*> *GetLinkPtr(void);
	void SetLinkPtr(CLink<CColModel*>*);
	void GetTrianglePoint(CVector &v, int i) const;

	CColModel& operator=(const CColModel& other);
};