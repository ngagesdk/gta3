#include "common.h"
#include "ColModel.h"
#include "Game.h"
#include "MemoryHeap.h"
#include "Collision.h"

void* re3StreamingAlloc(size_t size);

CColModel::CColModel(void)
{
	numSpheres = 0;
	spheres = nil;
	numLines = 0;
	lines = nil;
	numBoxes = 0;
	boxes = nil;
	numTriangles = 0;
	vertices = nil;
	triangles = nil;
	trianglePlanes = nil;
	level = CGame::currLevel;
	ownsCollisionVolumes = true;
#ifdef GTA_NGAGE
	ngFileOffset = -1;
	ngNumVertices = 0;
	ngFile = 0;
	ngOneBlock = false;
#endif
}

CColModel::~CColModel(void)
{
	RemoveCollisionVolumes();
}

void
CColModel::RemoveCollisionVolumes(void)
{
	CCollision::RemoveTrianglePlanes(this);	// also drops streamed triangles
#ifdef GTA_NGAGE
	if(ownsCollisionVolumes && ngOneBlock)
		NgReleaseVolumes();
	else
#endif
	if(ownsCollisionVolumes){
		RwFree(spheres);
		RwFree(lines);
		RwFree(boxes);
#ifdef GTA_NGAGE
		if(!IsStreamed())	// streamed: vertices and triangles share one block, freed above
#endif
		{
			RwFree(vertices);
			RwFree(triangles);
		}
	}
#ifdef GTA_NGAGE
	ngFileOffset = -1;
#endif
	numSpheres = 0;
	numLines = 0;
	numBoxes = 0;
	numTriangles = 0;
	spheres = nil;
	lines = nil;
	boxes = nil;
	vertices = nil;
	triangles = nil;
}

bool
CColModel::CalculateTrianglePlanes(void)
{
	PUSH_MEMID(MEMID_COLLISION);

	// HACK: allocate space for one more element plus 8 to stuff the link pointer into
#ifdef GTA_NGAGE
	trianglePlanes = (CColTrianglePlane*)NgColCacheAlloc(sizeof(CColTrianglePlane) * (numTriangles+1) + sizeof(void*));	// Collision.cpp arena
#else
	trianglePlanes = (CColTrianglePlane*)RwMalloc(sizeof(CColTrianglePlane) * (numTriangles+1) + sizeof(void*));
#endif
	if(trianglePlanes == nil){
		POP_MEMID();
		return false;
	}
	REGISTER_MEMPTR(&trianglePlanes);
	for(int i = 0; i < numTriangles; i++)
		trianglePlanes[i].Set(vertices, triangles[i]);

	POP_MEMID();
	return true;
}

void
CColModel::RemoveTrianglePlanes(void)
{
#ifdef GTA_NGAGE
	NgColCacheFree(trianglePlanes);
#else
	RwFree(trianglePlanes);
#endif
	trianglePlanes = nil;
}

void
CColModel::SetLinkPtr(CLink<CColModel*> *lptr)
{
	assert(trianglePlanes);
	*(CLink<CColModel*>**)ALIGNPTR(&trianglePlanes[numTriangles]) = lptr;
}

CLink<CColModel*>*
CColModel::GetLinkPtr(void)
{
	assert(trianglePlanes);
	return *(CLink<CColModel*>**)ALIGNPTR(&trianglePlanes[numTriangles]);
}

void
CColModel::GetTrianglePoint(CVector &v, int i) const
{
	v = vertices[i].Get();
}

CColModel&
CColModel::operator=(const CColModel &other)
{
	int i;
	int numVerts;

	CCollision::RemoveTrianglePlanes(this);
#ifdef GTA_NGAGE
	if(ngOneBlock){
		// the arrays below are reallocated one by one
		NgReleaseVolumes();
		numSpheres = numLines = numBoxes = 0;
		if(!IsStreamed())
			numTriangles = 0;
	}
#endif

	boundingSphere = other.boundingSphere;
	boundingBox = other.boundingBox;

	// copy spheres
	if(other.numSpheres){
		if(numSpheres != other.numSpheres){
			numSpheres = other.numSpheres;
			if(spheres)
				RwFree(spheres);
			spheres = (CColSphere*)RwMalloc(numSpheres*sizeof(CColSphere));
		}
		for(i = 0; i < numSpheres; i++)
			spheres[i] = other.spheres[i];
	}else{
		numSpheres = 0;
		if(spheres)
			RwFree(spheres);
		spheres = nil;
	}

	// copy lines
	if(other.numLines){
		if(numLines != other.numLines){
			numLines = other.numLines;
			if(lines)
				RwFree(lines);
			lines = (CColLine*)RwMalloc(numLines*sizeof(CColLine));
		}
		for(i = 0; i < numLines; i++)
			lines[i] = other.lines[i];
	}else{
		numLines = 0;
		if(lines)
			RwFree(lines);
		lines = nil;
	}

	// copy boxes
	if(other.numBoxes){
		if(numBoxes != other.numBoxes){
			numBoxes = other.numBoxes;
			if(boxes)
				RwFree(boxes);
			boxes = (CColBox*)RwMalloc(numBoxes*sizeof(CColBox));
		}
		for(i = 0; i < numBoxes; i++)
			boxes[i] = other.boxes[i];
	}else{
		numBoxes = 0;
		if(boxes)
			RwFree(boxes);
		boxes = nil;
	}

	// copy mesh
#ifdef GTA_NGAGE
	if(other.numTriangles && other.triangles == nil)
		CCollision::CalculateTrianglePlanes((CColModel*)&other);	// streamed: read it back first
	if(IsStreamed()){
		// our own streamed mesh goes; the copy is resident
		CCollision::RemoveTrianglePlanes(this);
		ngFileOffset = -1;
		numTriangles = 0;
	}
#endif
	if(other.numTriangles){
		// copy vertices
		numVerts = 0;
		for(i = 0; i < other.numTriangles; i++){
			if(other.triangles[i].a > numVerts)
				numVerts = other.triangles[i].a;
			if(other.triangles[i].b > numVerts)
				numVerts = other.triangles[i].b;
			if(other.triangles[i].c > numVerts)
				numVerts = other.triangles[i].c;
		}
		numVerts++;
		if(vertices)
			RwFree(vertices);
		if(numVerts){
			vertices = (CompressedVector*)re3StreamingAlloc(numVerts*sizeof(CompressedVector));
			for(i = 0; i < numVerts; i++)
				vertices[i] = other.vertices[i];
		}

		// copy triangles
		if(numTriangles != other.numTriangles){
			numTriangles = other.numTriangles;
			if(triangles)
				RwFree(triangles);
			triangles = (CColTriangle*)re3StreamingAlloc(numTriangles*sizeof(CColTriangle));
		}
		for(i = 0; i < numTriangles; i++)
			triangles[i] = other.triangles[i];
	}else{
		numTriangles = 0;
		if(triangles)
			RwFree(triangles);
		triangles = nil;
		if(vertices)
			RwFree(vertices);
		vertices = nil;
	}
	return *this;
}

#ifdef GTA_NGAGE
// free the one-block arrays (ngOneBlock); streamed vertices and triangles are
// not part of the block (they live in the collision cache)
void
CColModel::NgReleaseVolumes(void)
{
	void *block = spheres ? (void*)spheres : lines ? (void*)lines : boxes ? (void*)boxes :
		!IsStreamed() && vertices ? (void*)vertices : !IsStreamed() ? (void*)triangles : nil;
	if(block)
		RwFree(block);
	spheres = nil;
	lines = nil;
	boxes = nil;
	if(!IsStreamed()){
		vertices = nil;
		triangles = nil;
	}
	ngOneBlock = false;
}
#endif
